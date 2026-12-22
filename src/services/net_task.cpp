// net_task.cpp — описание модуля в net_task.h

#include "net_task.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <Preferences.h>

#include "clock_drift.h"
#include "core/alerts.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/rtc_ds3231.h"
#include "net_data.h"
#include "request_budget.h"

namespace net_task {

// --- Расписание, мс ---
static constexpr uint32_t WEATHER_PERIOD_MS = 15UL * 60 * 1000;
static constexpr uint32_t CURRENCY_PERIOD_MS = 60UL * 60 * 1000;
static constexpr uint32_t CRYPTO_PERIOD_MS = 15UL * 60 * 1000;
// Индексы меняются раз в сутки: чаще спрашивать — только тратить лимит запросов.
static constexpr uint32_t CRYPTO_INDEX_PERIOD_MS = 6UL * 60 * 60 * 1000;
// После ошибки пауза растёт: 2, 4, 8... 60 мин (lib/aegis_logic/request_budget).
static constexpr uint32_t WIFI_RETRY_MS = 20UL * 1000;         // новая попытка подключения
static constexpr uint32_t HTTP_TIMEOUT_MS = 10000;

// Флаги, которые выставляют другие задачи. volatile: читаем в цикле.
static volatile bool s_refreshRequested = false;
static volatile bool s_timeSyncedEvent = false;

void requestRefresh() {
    s_refreshRequested = true;
}

// Вызывается библиотекой SNTP (из чужой задачи), когда пришло время.
// Здесь только ставим флаг: I2C и лог — в своей задаче.
static void onTimeSync(struct timeval*) {
    s_timeSyncedEvent = true;
}

// Время из интернета пришло: сверить с DS3231, измерить уход, при нужде
// переписать (логика — lib/aegis_logic/clock_drift). Опорное время и
// последний уход хранятся в NVS «rtc», чтобы пережить перезагрузку.
// Ключи ref2/drift2: старые ref и drift записаны прежним неточным способом
// (ошибка до 1 с), брать их в расчёт нельзя.
static bool syncRtc() {
    Preferences p;
    p.begin("rtc", false);
    const int64_t ref = p.getLong64("ref2", 0);
    float drift = p.getFloat("drift2", NAN);
    bool rough = p.getBool("rough", false);
    const time_t now = time(nullptr);
    int64_t offsetMs = 0;
    clock_drift::Step st;
    switch (rtc_ds3231::readOffset(offsetMs)) {
        case rtc_ds3231::Offset::Ok:
            Serial.printf("DS3231: разница с точным временем %+lld мс\n", (long long)offsetMs);
            st = clock_drift::step(offsetMs, now, ref);
            break;
        case rtc_ds3231::Offset::Invalid:
            st.write = true;  // DS3231 пуст или неверен — просто записать
            break;
        case rtc_ds3231::Offset::Busy:
            break;  // не измерили — ничего не меняем до следующей сверки
    }
    bool saved = false;
    if (st.write) {
        saved = rtc_ds3231::saveSystemTime();
        if (saved) p.putLong64("ref2", time(nullptr));
    }
    if (!isnan(st.driftSPerDay)) {
        drift = st.driftSPerDay;
        rough = st.rough;
        p.putFloat("drift2", drift);
        p.putBool("rough", rough);
        Serial.printf("DS3231: уход %+.2f с за сутки%s\n", drift, rough ? " (грубо, меньше недели)" : "");
        if (fabsf(drift) > clock_drift::WARN_S_PER_DAY) {
            alerts::info("%s%+.1f%s", i18n::t("🕒 Часы DS3231 уходят на ", "🕒 The DS3231 clock drifts "), drift,
                         rough ? i18n::t(" с за сутки (оценка грубая, замер меньше недели). "
                                         "Проверь батарейку CR2032.",
                                         " s per day (a rough estimate, measured for less than a week). "
                                         "Check the CR2032 battery.")
                               : i18n::t(" с за сутки (норма меньше 0,2). "
                                         "Проверь батарейку CR2032 или замени модуль.",
                                         " s per day (normal is under 0.2). "
                                         "Check the CR2032 battery or replace the module."));
        }
    }
    p.end();
    state::modify([&](state::Snapshot& s) {
        s.rtcDriftSPerDay = drift;
        s.rtcDriftRough = rough;
    });
    return saved;
}

// Одно задание расписания. Результат задания — код HTTP: 200 — данные
// получены, иначе ошибка (0 — до запроса не дошло, меньше 0 — нет связи).
struct Job {
    const char* name;
    uint32_t periodMs;
    uint32_t nextMs = 0;    // когда запускать (millis)
    uint32_t fails = 0;     // ошибок подряд
    bool loaded = false;    // хоть раз получилось
    bool refused = false;   // сервер отказал по ключу или лимиту
    bool due(uint32_t now) const { return static_cast<int32_t>(now - nextMs) >= 0; }
    void done(uint32_t now, int code) {
        const bool ok = code == HTTP_CODE_OK;
        fails = ok ? 0 : fails + 1;
        loaded = loaded || ok;
        refused = request_budget::refusedByServer(code);
        const uint32_t wait = request_budget::nextDelayMs(periodMs, fails, code);
        nextMs = now + wait;
        if (!ok) {
            Serial.printf("Сеть: %s — ошибка %lu подряд, повтор через %lu мин\n", name, (unsigned long)fails,
                          (unsigned long)(wait / 60000));
        }
    }
    // Запустить сейчас, забыв прошлые ошибки (сменили ключ, нажали «обновить»).
    void force(uint32_t now) {
        nextMs = now;
        fails = 0;
        refused = false;
    }
    // Wi-Fi вернулся: торопимся, только если данных нет или была ошибка связи.
    // Иначе при плохой сети каждое переподключение тратило бы лимит запросов.
    void onReconnect(uint32_t now) {
        if (!refused && (!loaded || fails > 0)) force(now);
    }
};

static Job weatherJob{"погода", WEATHER_PERIOD_MS};
static Job currencyJob{"курсы", CURRENCY_PERIOD_MS};
static Job cryptoJob{"крипта", CRYPTO_PERIOD_MS};
static Job fearJob{"страх/жадность", CRYPTO_INDEX_PERIOD_MS};
static Job altJob{"альтсезон", CRYPTO_INDEX_PERIOD_MS};

static void setNetError(const char* where, const char* text) {
    Serial.printf("Сеть: %s: %s\n", where, text);
    state::modify([&](state::Snapshot& s) {
        snprintf(s.netError, sizeof(s.netError), "%s: %s", where, text);
    });
}

// GET по HTTPS. Возвращает код HTTP (меньше 0 — нет связи). Ответ — в body. extraHeader — например, ключ CoinMarketCap.
static int httpsGet(const char* url, String& body, const char* headerName = nullptr,
                     const char* headerValue = nullptr) {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();  // проверка сертификата сервера
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, url)) {
        return -1;
    }
    http.addHeader("Accept", "application/json");
    if (headerName != nullptr) {
        http.addHeader(headerName, headerValue);
    }
    const uint32_t t0 = millis();
    const int code = http.GET();
    const uint32_t dt = millis() - t0;
    if (code != HTTP_CODE_OK) {
        // 401 = неверный ключ, 404 = город не найден, 429 = слишком часто.
        // Тело ответа всё равно читаем: там сервер пишет, что не так.
        body = code > 0 ? http.getString() : String();
        Serial.printf("HTTP %d за %lu мс\n", code, (unsigned long)dt);
        http.end();
        return code;
    }
    body = http.getString();
    http.end();
    if (dt > 3000) {
        Serial.printf("Сеть: медленный ответ, %lu мс\n", (unsigned long)dt);
    }
    return code;
}

// Ответ пришёл, но не разобрался: это тоже ошибка, хотя код и 200.
static int failCode(int httpCode) { return httpCode == HTTP_CODE_OK ? 0 : httpCode; }

static int fetchWeather(const settings::Config& cfg) {
    if (cfg.owmKey.length() == 0 || cfg.city.length() == 0) {
        setNetError("погода", "не задан ключ (set owm) или город (set city)");
        return 0;
    }
    char city[96];
    net_data::urlEncode(cfg.city.c_str(), city, sizeof(city));
    // Ключ в адресе — так требует OpenWeatherMap; по HTTPS адрес зашифрован.
    String url = String("https://api.openweathermap.org/data/2.5/weather?q=") + city +
                 "&units=metric&lang=" + (cfg.lang == "en" ? String("en") : String("ru")) + "&appid=" + cfg.owmKey;
    String body;
    const int code = httpsGet(url.c_str(), body);

    net_data::Weather w;
    const char* err = nullptr;
    if (!net_data::parseWeather(body.c_str(), body.length(), w, &err)) {
        // При ошибке сервер тоже присылает JSON с причиной («Invalid API key»,
        // «city not found») — parseWeather её достаёт.
        setNetError("погода", body.length() > 0 ? err : "нет ответа");
        return failCode(code);
    }
    state::modify([&](state::Snapshot& s) {
        s.weather = w;
        s.weatherAtMs = millis();
    });
    Serial.printf("Погода: %s, %.1f C, %s\n", w.city, w.tempC, w.description);

    // Прогноз тем же ключом. Не получился — не страшно: текущая погода уже есть,
    // прогноз останется прошлый.
    url = String("https://api.openweathermap.org/data/2.5/forecast?q=") + city +
          "&units=metric&cnt=40&appid=" + cfg.owmKey;
    body = "";
    httpsGet(url.c_str(), body);
    net_data::Forecast f;
    if (net_data::parseForecast(body.c_str(), body.length(), f, &err)) {
        state::modify([&](state::Snapshot& s) { s.forecast = f; });
        Serial.printf("Прогноз: завтра %.0f..%.0f C\n", f.days[0].minC, f.days[0].maxC);
    } else {
        Serial.printf("Прогноз: %s\n", body.length() > 0 && err ? err : "нет ответа");
    }

    // Воздух на улице — раз в час, по координатам города из ответа погоды.
    static uint32_t lastAirMs = 0;
    if (!isnan(w.lat) && !isnan(w.lon) && (lastAirMs == 0 || millis() - lastAirMs >= 3600000UL)) {
        url = String("https://api.openweathermap.org/data/2.5/air_pollution?lat=") + String(w.lat, 3) +
              "&lon=" + String(w.lon, 3) + "&appid=" + cfg.owmKey;
        body = "";
        httpsGet(url.c_str(), body);
        net_data::OutdoorAir a;
        if (net_data::parseAirPollution(body.c_str(), body.length(), a, &err)) {
            lastAirMs = millis();
            state::modify([&](state::Snapshot& s) { s.outdoor = a; });
            Serial.printf("Воздух на улице: AQI %d, PM2.5 %.0f\n", a.aqi, a.pm25);
        } else {
            Serial.printf("Воздух на улице: %s\n", body.length() > 0 && err ? err : "нет ответа");
        }
    }
    return HTTP_CODE_OK;
}

static int fetchCurrency() {
    String body;
    const int code = httpsGet("https://open.er-api.com/v6/latest/USD", body);
    if (code != HTTP_CODE_OK) {
        setNetError("курсы", "нет ответа");
        return code;
    }
    net_data::Currency c;
    const char* err = nullptr;
    if (!net_data::parseCurrency(body.c_str(), body.length(), c, &err)) {
        setNetError("курсы", err);
        return 0;
    }
    state::modify([&](state::Snapshot& s) {
        s.currency = c;
        s.currencyAtMs = millis();
    });
    Serial.printf("Курсы: USD %.2f, EUR %.2f, RUB %.3f, CNY %.2f тенге\n", c.usdKzt, c.eurKzt,
                  c.rubKzt, c.cnyKzt);
    return HTTP_CODE_OK;
}

// --- CoinMarketCap: счётчик запросов -----------------------------------------------
// У ключа месячный лимит. Счётчик хранится в NVS «cmc» и виден в «Об
// устройстве» и /api/state: сразу заметно, если запросов стало слишком много.
static request_budget::Counter s_cmc;

// Дата по UTC, 0 — время ещё не известно.
static uint32_t utcDate() {
    const time_t now = time(nullptr);
    if (now < 1735689600) return 0;
    struct tm t;
    gmtime_r(&now, &t);
    return static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
}

static void showCmcCounter() {
    state::modify([](state::Snapshot& s) {
        s.cmcDay = s_cmc.day;
        s.cmcMonth = s_cmc.month;
    });
}

static void loadCmcCounter() {
    Preferences p;
    if (p.begin("cmc", true)) {
        s_cmc.dayKey = p.getUInt("date", 0);
        s_cmc.day = p.getUInt("day", 0);
        s_cmc.month = p.getUInt("month", 0);
        p.end();
    }
    showCmcCounter();
}

static int cmcGet(const settings::Config& cfg, const char* url, String& body) {
    const int code = httpsGet(url, body, "X-CMC_PRO_API_KEY", cfg.cmcKey.c_str());
    if (code <= 0) return code;  // до сервера не дошло — лимит не тронут
    s_cmc.add(utcDate());
    Preferences p;
    if (p.begin("cmc", false)) {
        p.putUInt("date", s_cmc.dayKey);
        p.putUInt("day", s_cmc.day);
        p.putUInt("month", s_cmc.month);
        p.end();
    }
    showCmcCounter();
    return code;
}

// Каждое задание начинает с прошлых значений: обновляется только своё поле,
// остальное не пропадает. Crypto меняет только эта задача, гонки нет.
static int fetchCrypto(const settings::Config& cfg) {
    if (cfg.cmcKey.length() == 0) {
        setNetError("крипта", "не задан ключ CoinMarketCap (set cmc)");
        return 0;
    }
    net_data::Crypto c = state::get().crypto;
    const char* err = nullptr;
    String body;
    const String url = String("https://pro-api.coinmarketcap.com/v3/cryptocurrency/quotes/latest?id=") +
                       net_data::coinIdList() + "&convert=USD";
    const int code = cmcGet(cfg, url.c_str(), body);
    if (!net_data::parseCryptoQuotes(body.c_str(), body.length(), c, &err)) {
        setNetError("крипта, цены", err);
        return failCode(code);
    }
    state::modify([&](state::Snapshot& s) {
        s.crypto = c;
        s.cryptoAtMs = millis();
    });
    Serial.printf("Крипта: BTC %.0f $ (%+.1f%%), запросов к CoinMarketCap: %lu за сутки, %lu за месяц\n",
                  c.coins[0].priceUsd, c.coins[0].change24hPct, (unsigned long)s_cmc.day,
                  (unsigned long)s_cmc.month);
    return HTTP_CODE_OK;
}

// Индекс страха/жадности или альтсезона: запросы одинаковые, разбор разный.
static int fetchCryptoIndex(const settings::Config& cfg, const char* what, const char* url,
                            bool (*parse)(const char*, size_t, net_data::Crypto&, const char**)) {
    if (cfg.cmcKey.length() == 0) return 0;  // об этом уже сказало задание цен
    net_data::Crypto c = state::get().crypto;
    const char* err = nullptr;
    String body;
    const int code = cmcGet(cfg, url, body);
    if (!parse(body.c_str(), body.length(), c, &err)) {
        setNetError(what, err);
        return failCode(code);
    }
    state::modify([&](state::Snapshot& s) { s.crypto = c; });
    Serial.printf("Крипта: страх/жадность %d, альтсезон %d\n", c.fearGreed, c.altcoinIndex);
    return HTTP_CODE_OK;
}

// --- Точка доступа для первой настройки ------------------------------------------
// Если Wi-Fi не задан, плата сама раздаёт сеть «AegisDesk-XXXX». Пароль
// случайный при каждом включении и виден только на экране и в логе:
// настроить плату может только тот, кто рядом с ней. Подключись к этой сети
// с телефона и открой http://192.168.4.1 — там форма настроек.
static bool s_apActive = false;

static void startAp() {
    if (s_apActive) {
        return;
    }
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char ssid[24];
    char pass[12];
    snprintf(ssid, sizeof(ssid), "AegisDesk-%02X%02X", mac[4], mac[5]);
    snprintf(pass, sizeof(pass), "%08lu", (unsigned long)(esp_random() % 100000000UL));
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(ssid, pass);
    s_apActive = true;
    state::modify([&](state::Snapshot& s) {
        s.apActive = true;
        snprintf(s.apSsid, sizeof(s.apSsid), "%s", ssid);
        snprintf(s.apPass, sizeof(s.apPass), "%s", pass);
    });
    Serial.printf("Wi-Fi: сеть не задана. Точка доступа «%s», пароль %s, "
                  "настройки на http://192.168.4.1\n", ssid, pass);
}

static void stopAp() {
    if (!s_apActive) {
        return;
    }
    WiFi.softAPdisconnect(true);
    s_apActive = false;
    state::modify([](state::Snapshot& s) { s.apActive = false; });
    Serial.println("Wi-Fi: точка доступа для настройки выключена");
}

// --- Wi-Fi ---------------------------------------------------------------------
static void startWifi(const settings::Config& cfg) {
    WiFi.disconnect();
    if (cfg.wifiSsid.length() == 0) {
        startAp();
        return;
    }
    Serial.printf("Wi-Fi: подключаюсь к «%s»\n", cfg.wifiSsid.c_str());
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
}

static void taskBody(void*) {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("aegisdesk");
    WiFi.setAutoReconnect(true);
    // Энергосбережение Wi-Fi выключено: иначе ответы от серверов
    // и (позже) голосовой поток приходят с задержками.
    WiFi.setSleep(false);

    loadCmcCounter();
    settings::Config cfg = settings::get();
    uint32_t cfgVersion = settings::version();
    startWifi(cfg);
    uint32_t lastWifiTryMs = millis();
    bool wasConnected = false;
    bool sntpStarted = false;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        const uint32_t now = millis();

        // Настройки поменялись командой set ... — перечитать.
        if (settings::version() != cfgVersion) {
            const settings::Config fresh = settings::get();
            const String oldCity = cfg.city;
            const String oldOwm = cfg.owmKey;
            const String oldCmc = cfg.cmcKey;
            const String oldTz = cfg.tz;
            const bool wifiChanged = fresh.wifiSsid != cfg.wifiSsid || fresh.wifiPass != cfg.wifiPass;
            cfg = fresh;
            cfgVersion = settings::version();
            if (wifiChanged) {
                startWifi(cfg);
                lastWifiTryMs = now;
            }
            if (sntpStarted && cfg.tz != oldTz) {  // только если пояс сменился
                configTzTime(cfg.tz.c_str(), "pool.ntp.org", "time.google.com");
            }
            // Скачать заново, только если сменились город или ключи
            // (громкость и прочее сюда не относятся).
            if (fresh.city != oldCity || fresh.owmKey != oldOwm || fresh.cmcKey != oldCmc) {
                s_refreshRequested = true;
            }
            if (fresh.cmcKey != oldCmc) {
                fearJob.force(now);
                altJob.force(now);
            }
        }

        const bool connected = WiFi.status() == WL_CONNECTED;
        state::modify([&](state::Snapshot& s) {
            s.wifiConfigured = cfg.wifiSsid.length() > 0;
            s.wifiConnected = connected;
            s.wifiRssi = connected ? WiFi.RSSI() : 0;
            if (connected) {
                snprintf(s.ip, sizeof(s.ip), "%s", WiFi.localIP().toString().c_str());
            } else {
                s.ip[0] = '\0';
            }
        });

        if (!connected) {
            if (wasConnected) {
                Serial.println("Wi-Fi: связь потеряна");
                wasConnected = false;
            }
            // Автопереподключение ядра иногда «застревает» — подталкиваем сами.
            if (cfg.wifiSsid.length() > 0 && now - lastWifiTryMs > WIFI_RETRY_MS) {
                lastWifiTryMs = now;
                startWifi(cfg);
            }
            continue;
        }

        if (!wasConnected) {
            wasConnected = true;
            stopAp();  // Wi-Fi работает — точка доступа для настройки больше не нужна
            Serial.printf("Wi-Fi: подключено, IP %s, сигнал %d дБм\n",
                          WiFi.localIP().toString().c_str(), WiFi.RSSI());
            if (!sntpStarted) {
                sntpStarted = true;
                sntp_set_time_sync_notification_cb(onTimeSync);
                // Время из интернета. Пояс — из настроек (TZ).
                configTzTime(cfg.tz.c_str(), "pool.ntp.org", "time.google.com");
            }
            // После (пере)подключения — сразу то, чего ещё нет или что не удалось.
            for (Job* j : {&weatherJob, &currencyJob, &cryptoJob, &fearJob, &altJob}) j->onReconnect(now);
        }

        if (s_timeSyncedEvent) {
            s_timeSyncedEvent = false;
            const bool saved = syncRtc();
            state::modify([](state::Snapshot& s) { s.timeSynced = true; });
            Serial.printf("Время: получено из интернета%s\n", saved ? ", записано в DS3231" : "");
        }

        if (s_refreshRequested) {
            s_refreshRequested = false;
            // Индексы крипты не торопим: они меняются раз в сутки.
            for (Job* j : {&weatherJob, &currencyJob, &cryptoJob}) j->force(now);
        }

        // Не больше одного задания за проход: между ними задача успевает
        // обновить состояние Wi-Fi и отреагировать на команды.
        if (weatherJob.due(now)) {
            weatherJob.done(now, fetchWeather(cfg));
        } else if (currencyJob.due(now)) {
            currencyJob.done(now, fetchCurrency());
        } else if (cryptoJob.due(now)) {
            cryptoJob.done(now, fetchCrypto(cfg));
        } else if (fearJob.due(now)) {
            fearJob.done(now, fetchCryptoIndex(cfg, "крипта, страх/жадность",
                                               "https://pro-api.coinmarketcap.com/v3/fear-and-greed/latest",
                                               net_data::parseFearGreed));
        } else if (altJob.due(now)) {
            altJob.done(now, fetchCryptoIndex(cfg, "крипта, альтсезон",
                                              "https://pro-api.coinmarketcap.com/v1/altcoin-season-index/latest",
                                              net_data::parseAltcoinIndex));
        }
    }
}

void start() {
    // Ядро 0 (там же работает сам Wi-Fi), приоритет 2 — ниже датчиков и ввода.
    // Стек побольше: HTTPS и разбор JSON.
    xTaskCreatePinnedToCore(taskBody, "net", 12288, nullptr, 2, nullptr, 0);
}

}  // namespace net_task
