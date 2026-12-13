// web_server.cpp — описание модуля в web_server.h

#include "web_server.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <math.h>

#include "core/settings.h"
#include "core/state.h"
#include "net_data.h"
#include "services/audio.h"
#include "services/cam_stream.h"

namespace web_server {

static WebServer s_server(80);

// --- Помощники HTML -------------------------------------------------------------

// Экранирование для HTML: город «<script>» не должен стать кодом страницы.
static String esc(const String& in) {
    String out;
    out.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); ++i) {
        const char c = in[i];
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

static String num(float v, int decimals) {
    return isnan(v) ? String("—") : String(v, decimals);
}

// Общая шапка: тёмная тема, крупный шрифт для телефона.
static String pageStart(const char* title, bool autoRefresh = false) {
    String h = F("<!DOCTYPE html><html lang='ru'><head><meta charset='utf-8'>"
                 "<meta name='viewport' content='width=device-width,initial-scale=1'>");
    if (autoRefresh) {
        h += F("<meta http-equiv='refresh' content='10'>");
    }
    h += "<title>";
    h += title;
    h += F("</title><style>"
           "body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:16px;max-width:640px}"
           "h1{font-size:1.4em;margin:0 0 12px}h2{font-size:1.1em;margin:20px 0 6px;color:#9cf}"
           "table{border-collapse:collapse;width:100%}td{padding:4px 6px;border-bottom:1px solid #333}"
           "td:first-child{color:#aaa;width:45%}a{color:#9cf}"
           "label{display:block;margin-top:12px;color:#aaa}"
           "input{width:100%;box-sizing:border-box;padding:8px;font-size:1em;background:#222;color:#eee;border:1px solid #444;border-radius:6px}"
           "button{margin-top:16px;padding:10px 20px;font-size:1em;border:0;border-radius:6px;background:#2a7;color:#fff}"
           ".good{color:#4c4}.mod{color:#ec4}.bad{color:#e44}.muted{color:#888;font-size:.9em}"
           "</style></head><body>");
    return h;
}

static const char* levelClass(air_quality::Level l) {
    switch (l) {
        case air_quality::Level::Good: return "good";
        case air_quality::Level::Moderate: return "mod";
        case air_quality::Level::Bad: return "bad";
        default: return "muted";
    }
}

static void row(String& h, const char* name, const String& value) {
    h += "<tr><td>";
    h += name;
    h += "</td><td>";
    h += value;
    h += "</td></tr>";
}

// --- Доступ к настройкам ------------------------------------------------------------

// true — можно показывать и менять настройки. Иначе ответ уже отправлен.
static bool authorized() {
    const state::Snapshot s = state::get();
    // Режим первой настройки: в сеть платы пускает пароль с экрана.
    if (s.apActive && s_server.client().localIP() == WiFi.softAPIP()) {
        return true;
    }
    const String pass = settings::get().webPass;
    if (pass.length() == 0) {
        String h = pageStart("Настройки закрыты");
        h += F("<h1>Настройки закрыты</h1><p>Пароль страницы не задан. В мониторе порта "
               "набери <b>set webpass твой_пароль</b>, затем войди с логином <b>admin</b>.</p>"
               "<p><a href='/'>← Назад</a></p></body></html>");
        s_server.send(403, "text/html; charset=utf-8", h);
        return false;
    }
    if (!s_server.authenticate("admin", pass.c_str())) {
        s_server.requestAuthentication(BASIC_AUTH, "AegisDesk");
        return false;
    }
    return true;
}

// --- Страницы -------------------------------------------------------------------------

static void handleRoot() {
    const state::Snapshot s = state::get();
    String h = pageStart("AegisDesk", true);
    h += F("<h1>AegisDesk</h1>");

    h += F("<h2>Воздух</h2><p class='");
    h += levelClass(s.airResult.overall);
    h += "'><b>";
    h += air_quality::levelName(s.airResult.overall);
    h += "</b>. ";
    h += s.airResult.advice;
    h += F("</p><table>");
    row(h, "CO₂, ppm", num(s.air.co2Ppm, 0));
    row(h, "PM2.5, мкг/м³", num(s.air.pm25, 1));
    row(h, "Температура, °C", num(s.air.temperatureC, 1));
    row(h, "Влажность, %", num(s.air.humidityPct, 0));
    row(h, "VOC / NOx", num(s.air.vocIndex, 0) + " / " + num(s.air.noxIndex, 0));
    h += F("</table>");

    h += F("<h2>Радиация</h2><table>");
    row(h, "Сейчас, мкР/ч", (s.radAlarm ? String("<b class='bad'>ТРЕВОГА</b> ") : String()) +
                                 num(s.radDynamic, 1));
    row(h, "Свой фон / порог", num(s.radBaseline, 1) + " / " + num(s.radThreshold, 1));
    h += F("</table>");

    if (s.weather.valid) {
        h += F("<h2>Погода</h2><table>");
        row(h, esc(s.weather.city).c_str(),
            String(s.weather.tempC, 0) + " °C, " + esc(s.weather.description));
        row(h, "Ветер", num(s.weather.windMs, 1) + " м/с " +
                            net_data::windDirection(s.weather.windDeg));
        h += F("</table>");
    }

    if (s.crypto.valid || s.currency.valid) {
        h += F("<h2>Рынки</h2><table>");
        for (const net_data::Coin& c : s.crypto.coins) {
            if (!isnan(c.priceUsd)) {
                row(h, c.symbol, "$" + String(c.priceUsd, c.priceUsd < 10 ? 4 : 0) + " (" +
                                     num(c.change24hPct, 1) + "%)");
            }
        }
        if (s.currency.valid) {
            row(h, "USD / EUR / RUB, ₸", num(s.currency.usdKzt, 2) + " / " +
                                            num(s.currency.eurKzt, 2) + " / " +
                                            num(s.currency.rubKzt, 2));
        }
        h += F("</table>");
    }

    // Радио: управление ссылками. Без пароля: худшее, что может сделать
    // сосед по Wi-Fi, — включить музыку.
    h += F("<h2>Радио</h2><p>");
    if (s.radioIndex >= 0) {
        h += "Играет: <b>";
        h += esc(s.radioName);
        h += "</b>";
        if (s.streamTitle[0]) {
            h += " — ";
            h += esc(s.streamTitle);
        }
        h += "<br>";
    }
    for (int i = 0; i < audio::stationCount(); ++i) {
        char name[32];
        audio::stationName(i, name, sizeof(name));
        h += "<a href='/radio?n=";
        h += i + 1;
        h += "'>";
        h += esc(name);
        h += "</a> &nbsp; ";
    }
    h += F("<br><a href='/radio?off=1'>Выключить</a> &nbsp; Громкость ");
    h += s.volume;
    h += F(": <a href='/radio?vol=-2'>тише</a> / <a href='/radio?vol=2'>громче</a></p>");
    if (s.voiceReply[0]) {
        h += F("<p class='muted'>Голос: ");
        if (s.voiceHeard[0]) {
            h += "«";
            h += esc(s.voiceHeard);
            h += "» → ";
        }
        h += esc(s.voiceReply);
        h += "</p>";
    }

    // Камера: ссылка на порт 81 (там свои проверки: только своя сеть и пароль).
    h += F("<h2>Камера</h2><p>");
    if (s.camSwitchOn && s.wifiConnected) {
        h += "<a href='http://";
        h += s.ip;
        h += ":";
        h += cam_stream::PORT;
        h += F("/'>Смотреть видео</a> (только из домашней сети или VPN, логин admin)");
    } else {
        h += F("Выключена тумблером");
    }
    h += "</p>";

    h += F("<h2>Устройство</h2><table>");
    row(h, "Wi-Fi", s.wifiConnected ? String(s.wifiRssi) + " дБм, " + s.ip : String("нет"));
    row(h, "Питание", s.usbPower ? "USB" : "аккумулятор");
    row(h, "Работает", String(millis() / 3600000UL) + " ч " + String(millis() / 60000UL % 60) + " мин");
    row(h, "Память SRAM / PSRAM, КБ",
        String(ESP.getFreeHeap() / 1024) + " / " + String(ESP.getFreePsram() / 1024));
    h += F("</table><p><a href='/settings'>Настройки →</a> &nbsp; "
           "<a href='/api/state'>JSON</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// Подписи полей формы. Порядок — как в core/settings.
static const char* fieldLabel(const char* name) {
    if (!strcmp(name, "ssid")) return "Имя сети Wi-Fi (2,4 ГГц)";
    if (!strcmp(name, "pass")) return "Пароль Wi-Fi";
    if (!strcmp(name, "owm")) return "Ключ OpenWeatherMap";
    if (!strcmp(name, "city")) return "Город для погоды (Petropavlovsk,KZ)";
    if (!strcmp(name, "cmc")) return "Ключ CoinMarketCap";
    if (!strcmp(name, "tz")) return "Часовой пояс POSIX (UTC+5 = &lt;+05&gt;-5)";
    if (!strcmp(name, "tg")) return "Токен Telegram-бота (от @BotFather)";
    if (!strcmp(name, "chat")) return "ID чата Telegram";
    if (!strcmp(name, "report")) return "Ежедневная сводка, час 0–23 (пусто — нет)";
    if (!strcmp(name, "webpass")) return "Пароль этой страницы (логин admin)";
    if (!strcmp(name, "voice")) return "Сервер голоса (http://192.168.1.10:8765)";
    if (!strcmp(name, "vkey")) return "Ключ сервера голоса (как AEGIS_KEY на сервере)";
    if (!strcmp(name, "vol")) return "Громкость 0–21";
    if (!strcmp(name, "radio")) return "Свои станции: Имя|адрес;Имя|адрес (пусто — встроенные)";
    if (!strcmp(name, "wake")) return "Слово-активатор «Hi ESP»: 0 — выключен, пусто — включён";
    return name;
}

static void handleSettingsGet() {
    if (!authorized()) return;
    String h = pageStart("Настройки AegisDesk");
    h += F("<h1>Настройки</h1><form method='post' action='/settings'>");
    for (int i = 0; i < settings::fieldCount(); ++i) {
        const char* name = settings::fieldName(i);
        const String value = settings::fieldValue(i);
        h += "<label>";
        h += fieldLabel(name);
        h += "</label><input name='";
        h += name;
        if (settings::fieldSecret(i)) {
            // Секреты не выводим: только отметка, что значение есть.
            h += "' type='password' autocomplete='off' placeholder='";
            h += value.length() > 0 ? "задано — пусто оставит как есть" : "не задано";
            h += "'>";
        } else {
            h += "' value='";
            h += esc(value);
            h += "'>";
        }
    }
    h += F("<button type='submit'>Сохранить</button></form>"
           "<p class='muted'>Пустое поле — оставить как было. «-» — очистить. "
           "Wi-Fi и ключи применяются сразу, без перезагрузки.</p>"
           "<p><a href='/'>← Назад</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleSettingsPost() {
    if (!authorized()) return;
    int changed = 0;
    for (int i = 0; i < settings::fieldCount(); ++i) {
        const char* name = settings::fieldName(i);
        if (!s_server.hasArg(name)) continue;
        String v = s_server.arg(name);
        v.trim();
        if (v.length() == 0) continue;     // пусто — не трогаем
        if (v == "-") v = "";              // «-» — очистить
        if (v == settings::fieldValue(i)) continue;
        settings::set(name, v);
        Serial.printf("Веб: изменена настройка %s\n", name);  // значение в лог не пишем
        ++changed;
    }
    String h = pageStart("Сохранено");
    h += F("<h1>Сохранено</h1><p>Изменено настроек: ");
    h += changed;
    h += F("</p><p><a href='/settings'>← К настройкам</a> &nbsp; <a href='/'>На главную</a></p>"
           "</body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// JSON без секретов: показания и состояние.
static void handleApiState() {
    const state::Snapshot s = state::get();
    JsonDocument doc;
    auto put = [](JsonObject o, const char* k, float v) {
        if (isnan(v)) o[k] = nullptr; else o[k] = v;
    };
    JsonObject air = doc["air"].to<JsonObject>();
    air["level"] = air_quality::levelName(s.airResult.overall);
    air["advice"] = s.airResult.advice;
    put(air, "co2", s.air.co2Ppm);
    put(air, "pm25", s.air.pm25);
    put(air, "temperature", s.air.temperatureC);
    put(air, "humidity", s.air.humidityPct);
    put(air, "voc", s.air.vocIndex);
    put(air, "nox", s.air.noxIndex);
    JsonObject rad = doc["radiation"].to<JsonObject>();
    put(rad, "dynamic", s.radDynamic);
    put(rad, "baseline", s.radBaseline);
    put(rad, "threshold", s.radThreshold);
    rad["alarm"] = s.radAlarm;
    if (s.weather.valid) {
        JsonObject w = doc["weather"].to<JsonObject>();
        w["city"] = s.weather.city;
        put(w, "temp", s.weather.tempC);
        w["description"] = s.weather.description;
    }
    JsonObject dev = doc["device"].to<JsonObject>();
    dev["uptime_s"] = millis() / 1000;
    dev["wifi_rssi"] = s.wifiRssi;
    dev["usb_power"] = s.usbPower;
    dev["time_synced"] = s.timeSynced;
    JsonObject snd = doc["sound"].to<JsonObject>();
    snd["volume"] = s.volume;
    snd["station"] = s.radioIndex >= 0 ? s.radioName : "";
    snd["title"] = s.streamTitle;
    snd["heard"] = s.voiceHeard;
    snd["reply"] = s.voiceReply;

    String out;
    serializeJson(doc, out);
    s_server.send(200, "application/json; charset=utf-8", out);
}

static void handleRadio() {
    if (s_server.hasArg("n")) {
        audio::radioPlay(s_server.arg("n").toInt() - 1);
    } else if (s_server.hasArg("off")) {
        audio::radioStop();
    } else if (s_server.hasArg("vol")) {
        audio::setVolume(state::get().volume + s_server.arg("vol").toInt());
    }
    // Назад на главную; через секунду там уже новое состояние.
    s_server.sendHeader("Location", "/");
    s_server.send(303, "text/plain", "");
}

static void handleNotFound() {
    // В режиме точки доступа телефон проверяет «есть ли интернет» по своим
    // адресам — отправляем его на страницу настроек.
    if (state::get().apActive) {
        s_server.sendHeader("Location", "http://192.168.4.1/settings");
        s_server.send(302, "text/plain", "");
        return;
    }
    s_server.send(404, "text/plain; charset=utf-8", "Нет такой страницы");
}

static void taskBody(void*) {
    s_server.on("/", HTTP_GET, handleRoot);
    s_server.on("/settings", HTTP_GET, handleSettingsGet);
    s_server.on("/settings", HTTP_POST, handleSettingsPost);
    s_server.on("/api/state", HTTP_GET, handleApiState);
    s_server.on("/radio", HTTP_GET, handleRadio);
    s_server.onNotFound(handleNotFound);

    bool started = false;
    bool mdnsStarted = false;
    for (;;) {
        const bool up = WiFi.status() == WL_CONNECTED || WiFi.getMode() & WIFI_AP;
        if (up && !started) {
            s_server.begin();
            started = true;
            Serial.println("Веб: сервер запущен на порту 80");
        }
        if (WiFi.status() == WL_CONNECTED && !mdnsStarted) {
            // Имя aegisdesk.local вместо IP-адреса.
            mdnsStarted = MDNS.begin("aegisdesk");
            if (mdnsStarted) {
                MDNS.addService("http", "tcp", 80);
                Serial.printf("Веб: http://aegisdesk.local или http://%s\n",
                              WiFi.localIP().toString().c_str());
            }
        }
        if (started) {
            s_server.handleClient();
        }
        vTaskDelay(pdMS_TO_TICKS(started ? 5 : 1000));
    }
}

void start() {
    // Ядро 0, приоритет 1. Стек: страница собирается в String (несколько КБ в куче).
    xTaskCreatePinnedToCore(taskBody, "web", 8192, nullptr, 1, nullptr, 0);
}

}  // namespace web_server
