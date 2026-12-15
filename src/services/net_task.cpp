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

namespace net_task {

// --- Расписание, мс ---
static constexpr uint32_t WEATHER_PERIOD_MS = 15UL * 60 * 1000;
static constexpr uint32_t CURRENCY_PERIOD_MS = 60UL * 60 * 1000;
static constexpr uint32_t CRYPTO_PERIOD_MS = 15UL * 60 * 1000;
static constexpr uint32_t RETRY_MS = 2UL * 60 * 1000;          // после ошибки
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
static bool syncRtc() {
    Preferences p;
    p.begin("rtc", false);
    const int64_t ref = p.getLong64("ref", 0);
    float drift = p.getFloat("drift", NAN);
    const time_t now = time(nullptr);
    int64_t rtcNow = 0;
    clock_drift::Step st;
    if (rtc_ds3231::readUnix(rtcNow)) {
        st = clock_drift::step(rtcNow, now, ref);
    } else {
        st.write = true;  // DS3231 пуст или неверен — просто записать
    }
    bool saved = false;
    if (st.write) {
        saved = rtc_ds3231::saveSystemTime();
        if (saved) p.putLong64("ref", now);
    }
    if (!isnan(st.driftSPerDay)) {
        drift = st.driftSPerDay;
        p.putFloat("drift", drift);
        Serial.printf("DS3231: уход %+.1f с за сутки\n", drift);
        if (fabsf(drift) > clock_drift::WARN_S_PER_DAY) {
            alerts::info(i18n::t("🕒 Часы DS3231 уходят на %+.1f с за сутки (норма меньше 0,2). "
                                 "Проверь батарейку CR2032 или замени модуль.",
                                 "🕒 The DS3231 clock drifts %+.1f s per day (normal is under 0.2). "
                                 "Check the CR2032 battery or replace the module."),
                         drift);
        }
    }
    p.end();
    state::modify([&](state::Snapshot& s) { s.rtcDriftSPerDay = drift; });
    return saved;
}

// Одно задание расписания.
struct Job {
    const char* name;
    uint32_t periodMs;
    uint32_t nextMs = 0;  // когда запускать (millis)
    bool due(uint32_t now) const { return static_cast<int32_t>(now - nextMs) >= 0; }
    void done(uint32_t now, bool ok) { nextMs = now + (ok ? periodMs : RETRY_MS); }
};

static Job weatherJob{"погода", WEATHER_PERIOD_MS};
static Job currencyJob{"курсы", CURRENCY_PERIOD_MS};
static Job cryptoJob{"крипта", CRYPTO_PERIOD_MS};

static void setNetError(const char* where, const char* text) {
    Serial.printf("Сеть: %s: %s\n", where, text);
    state::modify([&](state::Snapshot& s) {
        snprintf(s.netError, sizeof(s.netError), "%s: %s", where, text);
    });
}

// GET по HTTPS. Ответ — в body. extraHeader — например, ключ CoinMarketCap.
static bool httpsGet(const char* url, String& body, const char* headerName = nullptr,
                     const char* headerValue = nullptr) {
    NetworkClientSecure client;
    client.useBuiltinCACertBundle();  // проверка сертификата сервера
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(client, url)) {
        return false;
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
        return false;
    }
    body = http.getString();
    http.end();
    if (dt > 3000) {
        Serial.printf("Сеть: медленный ответ, %lu мс\n", (unsigned long)dt);
    }
    return true;
}

static bool fetchWeather(const settings::Config& cfg) {
    if (cfg.owmKey.length() == 0 || cfg.city.length() == 0) {
        setNetError("погода", "не задан ключ (set owm) или город (set city)");
        return false;
    }
    char city[96];
    net_data::urlEncode(cfg.city.c_str(), city, sizeof(city));
    // Ключ в адресе — так требует OpenWeatherMap; по HTTPS адрес зашифрован.
    String url = String("https://api.openweathermap.org/data/2.5/weather?q=") + city +
                 "&units=metric&lang=" + (cfg.lang == "en" ? String("en") : String("ru")) + "&appid=" + cfg.owmKey;
    String body;
    httpsGet(url.c_str(), body);

    net_data::Weather w;
    const char* err = nullptr;
    if (!net_data::parseWeather(body.c_str(), body.length(), w, &err)) {
        // При ошибке сервер тоже присылает JSON с причиной («Invalid API key»,
        // «city not found») — parseWeather её достаёт.
        setNetError("погода", body.length() > 0 ? err : "нет ответа");
        return false;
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
    return true;
}

static bool fetchCurrency() {
    String body;
    if (!httpsGet("https://open.er-api.com/v6/latest/USD", body)) {
        setNetError("курсы", "нет ответа");
        return false;
    }
    net_data::Currency c;
    const char* err = nullptr;
    if (!net_data::parseCurrency(body.c_str(), body.length(), c, &err)) {
        setNetError("курсы", err);
        return false;
    }
    state::modify([&](state::Snapshot& s) {
        s.currency = c;
        s.currencyAtMs = millis();
    });
    Serial.printf("Курсы: USD %.2f, EUR %.2f, RUB %.3f, CNY %.2f тенге\n", c.usdKzt, c.eurKzt,
                  c.rubKzt, c.cnyKzt);
    return true;
}

static bool fetchCrypto(const settings::Config& cfg) {
    if (cfg.cmcKey.length() == 0) {
        setNetError("крипта", "не задан ключ CoinMarketCap (set cmc)");
        return false;
    }
    // Начинаем с прошлых значений: если один из трёх запросов не прошёл,
    // остальное всё равно обновится, а не пропадёт.
    net_data::Crypto c = state::get().crypto;
    const char* key = cfg.cmcKey.c_str();
    const char* err = nullptr;
    String body;

    String url = String("https://pro-api.coinmarketcap.com/v3/cryptocurrency/quotes/latest?id=") +
                 net_data::coinIdList() + "&convert=USD";
    httpsGet(url.c_str(), body, "X-CMC_PRO_API_KEY", key);
    const bool pricesOk = net_data::parseCryptoQuotes(body.c_str(), body.length(), c, &err);
    if (!pricesOk) setNetError("крипта, цены", err);

    httpsGet("https://pro-api.coinmarketcap.com/v3/fear-and-greed/latest", body,
             "X-CMC_PRO_API_KEY", key);
    if (!net_data::parseFearGreed(body.c_str(), body.length(), c, &err)) {
        setNetError("крипта, страх/жадность", err);
    }

    httpsGet("https://pro-api.coinmarketcap.com/v1/altcoin-season-index/latest", body,
             "X-CMC_PRO_API_KEY", key);
    if (!net_data::parseAltcoinIndex(body.c_str(), body.length(), c, &err)) {
        setNetError("крипта, альтсезон", err);
    }

    state::modify([&](state::Snapshot& s) {
        s.crypto = c;
        if (pricesOk) s.cryptoAtMs = millis();
    });
    if (pricesOk) {
        Serial.printf("Крипта: BTC %.0f $ (%+.1f%%), страх/жадность %d, альтсезон %d\n",
                      c.coins[0].priceUsd, c.coins[0].change24hPct, c.fearGreed, c.altcoinIndex);
    }
    return pricesOk;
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
            // После (пере)подключения — сразу всё обновить.
            weatherJob.nextMs = currencyJob.nextMs = cryptoJob.nextMs = now;
        }

        if (s_timeSyncedEvent) {
            s_timeSyncedEvent = false;
            const bool saved = syncRtc();
            state::modify([](state::Snapshot& s) { s.timeSynced = true; });
            Serial.printf("Время: получено из интернета%s\n", saved ? ", записано в DS3231" : "");
        }

        if (s_refreshRequested) {
            s_refreshRequested = false;
            weatherJob.nextMs = currencyJob.nextMs = cryptoJob.nextMs = now;
        }

        // Не больше одного задания за проход: между ними задача успевает
        // обновить состояние Wi-Fi и отреагировать на команды.
        if (weatherJob.due(now)) {
            weatherJob.done(now, fetchWeather(cfg));
        } else if (currencyJob.due(now)) {
            currencyJob.done(now, fetchCurrency());
        } else if (cryptoJob.due(now)) {
            cryptoJob.done(now, fetchCrypto(cfg));
        }
    }
}

void start() {
    // Ядро 0 (там же работает сам Wi-Fi), приоритет 2 — ниже датчиков и ввода.
    // Стек побольше: HTTPS и разбор JSON.
    xTaskCreatePinnedToCore(taskBody, "net", 12288, nullptr, 2, nullptr, 0);
}

}  // namespace net_task
