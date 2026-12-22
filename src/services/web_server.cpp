// web_server.cpp — описание модуля в web_server.h

#include "web_server.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Update.h>
#include <WiFi.h>
#include <math.h>

#include "audio_dsp.h"
#include "services/ota_github.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "login_guard.h"
#include "net_data.h"
#include "services/audio.h"
#include "services/cam_stream.h"
#include "services/history_log.h"
#include "services/restart.h"
#include "services/rollback.h"
#include "services/web_auth.h"
#include "services/wake_word.h"

namespace web_server {

static WebServer s_server(80);

using i18n::t;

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

// Общая шапка: те же цвета, что на экране (ui/theme), карточки, меню
// страниц и переключатель языка RU / EN. Язык перечитывается на каждый запрос.
static String pageStart(const char* title, bool autoRefresh = false) {
    i18n::refresh();
    String h = F("<!DOCTYPE html><html lang='");
    h += i18n::en() ? "en" : "ru";
    h += F("'><head><meta charset='utf-8'>"
           "<meta name='viewport' content='width=device-width,initial-scale=1'>");
    if (autoRefresh) {
        h += F("<meta http-equiv='refresh' content='10'>");
    }
    h += "<title>";
    h += title;
    h += F("</title><style>"
           ":root{--bg:#0E1116;--card:#1A2029;--hi:#242C38;--ac:#2EC4B6;--tx:#E8EDF2;--mu:#8A96A3}"
           "body{font-family:system-ui,sans-serif;background:var(--bg);color:var(--tx);margin:0 auto;"
           "padding:12px;max-width:680px}"
           "nav{display:flex;flex-wrap:wrap;gap:6px;align-items:center;margin-bottom:14px}"
           "nav>b{color:var(--ac);font-size:1.15em;margin-right:auto}"
           "nav a{color:var(--tx);text-decoration:none;background:var(--card);padding:7px 12px;"
           "border-radius:10px;font-size:.9em}"
           "nav form{margin:0}nav button{margin:0;padding:7px 10px;font-size:.85em;background:var(--hi);color:var(--tx)}"
           "nav button.on{background:var(--ac);color:#06201D}"
           "h1{font-size:1.35em;margin:4px 0 12px}"
           "h2{font-size:.8em;margin:0 0 8px;color:var(--mu);font-weight:600;text-transform:uppercase;letter-spacing:.06em}"
           ".card{background:var(--card);border-radius:14px;padding:14px;margin-bottom:12px}"
           "table{border-collapse:collapse;width:100%}td{padding:6px 4px;border-bottom:1px solid var(--hi)}"
           "tr:last-child td{border:0}td:first-child{color:var(--mu);width:45%}a{color:var(--ac)}"
           "label{display:block;margin-top:12px;color:var(--mu);font-size:.9em}"
           "input{width:100%;box-sizing:border-box;padding:10px;font-size:1em;background:var(--bg);color:var(--tx);"
           "border:1px solid var(--hi);border-radius:10px}input:focus{outline:0;border-color:var(--ac)}"
           "button{margin-top:16px;padding:10px 20px;font-size:1em;border:0;border-radius:12px;"
           "background:var(--ac);color:#06201D;font-weight:600;cursor:pointer}"
           ".inline button{margin:4px 4px 0 0;padding:8px 12px;background:var(--hi);color:var(--tx);font-weight:400}"
           ".big{font-size:1.3em;font-weight:600;margin:0 0 6px}"
           ".good{color:#3DDC84}.mod{color:#FFB020}.bad{color:#FF4D4F}.muted{color:var(--mu);font-size:.9em}"
           "</style></head><body><nav><b>AegisDesk</b>");
    h += "<a href='/'>";
    h += t("Главная", "Home");
    h += "</a><a href='/history'>";
    h += t("Графики", "Charts");
    h += "</a><a href='/settings'>";
    h += t("Настройки", "Settings");
    h += F("</a><form method='post' action='/lang'><button name='l' value='ru'");
    h += i18n::en() ? "" : " class='on'";
    h += F(">RU</button> <button name='l' value='en'");
    h += i18n::en() ? " class='on'" : "";
    h += F(">EN</button></form></nav>");
    return h;
}

// Начало и конец карточки с заголовком.
static void cardStart(String& h, const char* title) {
    h += "<div class='card'><h2>";
    h += title;
    h += "</h2>";
}
static void cardEnd(String& h) { h += "</div>"; }

static const char* levelText(air_quality::Level l) {
    return i18n::en() ? air_quality::levelNameEn(l) : air_quality::levelName(l);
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

static uint32_t clientIp() { return static_cast<uint32_t>(s_server.client().remoteIP()); }

// true — можно показывать и менять настройки. Иначе ответ уже отправлен.
static bool authorized() {
    const state::Snapshot s = state::get();
    // Режим первой настройки: в сеть платы пускает пароль с экрана.
    if (s.apActive && s_server.client().localIP() == WiFi.softAPIP()) {
        return true;
    }
    const String pass = settings::get().webPass;
    if (pass.length() == 0) {
        String h = pageStart(t("Настройки закрыты", "Settings locked"));
        h += t("<h1>Настройки закрыты</h1><div class='card'>Пароль страницы не задан. В мониторе порта "
               "набери <b>set webpass твой_пароль</b>, затем войди с логином <b>admin</b>.</div>",
               "<h1>Settings locked</h1><div class='card'>No page password yet. In the serial monitor "
               "type <b>set webpass your_password</b>, then log in as <b>admin</b>.</div>");
        h += F("</body></html>");
        s_server.send(403, "text/html; charset=utf-8", h);
        return false;
    }
    // Защита от перебора: после 5 неверных паролей подряд — минута ожидания.
    const uint32_t wait = web_auth::lockedSeconds(clientIp());
    if (wait > 0) {
        s_server.sendHeader("Retry-After", String(wait));
        s_server.send(429, "text/plain; charset=utf-8",
                      t("Слишком много неверных паролей. Подожди минуту.",
                        "Too many wrong passwords. Wait a minute."));
        return false;
    }
    if (!s_server.authenticate("admin", pass.c_str())) {
        // Первый заход браузера идёт без пароля — это не ошибка, не считаем.
        if (s_server.hasHeader("Authorization")) web_auth::report(clientIp(), false);
        s_server.requestAuthentication(BASIC_AUTH, "AegisDesk");
        return false;
    }
    web_auth::report(clientIp(), true);
    return true;
}

// Защита форм от чужих сайтов (CSRF). Браузер запоминает пароль admin и сам
// подставляет его. Без этой проверки вредная страница, открытая в том же
// браузере, могла бы отправить форму на http://aegisdesk.local/settings.
// Любой POST от браузера несёт заголовок Origin (старые — Referer): он должен
// указывать на сами часы. Нет обоих заголовков — это не браузер (curl, скрипт),
// такому запросу всё равно нужен пароль.
static bool sameOrigin() {
    const String host = s_server.hostHeader();
    const String origin = s_server.header("Origin");
    if (origin.length() > 0) {
        return origin == "http://" + host;
    }
    const String referer = s_server.header("Referer");
    if (referer.length() > 0) {
        return referer.startsWith("http://" + host + "/");
    }
    return true;
}

// Клиент из той же домашней сети, что и часы (адрес в той же подсети, или
// телефон подключён к точке доступа часов). Таким показания видны без пароля.
// Из другой сети (проброс порта на роутере, интернет) адрес чужой — нужен
// пароль. Только для просмотра: настройки, камера, обновление — всегда с паролем.
static bool sameNetwork() {
    const IPAddress client = s_server.client().remoteIP();
    if (WiFi.softAPIP() != IPAddress(0, 0, 0, 0)) {
        const IPAddress ap = WiFi.softAPIP();
        const IPAddress mask = WiFi.softAPSubnetMask();
        if ((static_cast<uint32_t>(client) & static_cast<uint32_t>(mask)) ==
            (static_cast<uint32_t>(ap) & static_cast<uint32_t>(mask))) {
            return true;
        }
    }
    if (WiFi.status() != WL_CONNECTED) return false;
    const uint32_t mask = static_cast<uint32_t>(WiFi.subnetMask());
    // Роутер при пробросе порта может подставлять свой адрес вместо адреса
    // клиента (NAT loopback): тогда весь интернет выглядит как «шлюз из своей
    // сети». Поэтому адрес шлюза считаем чужим — с него нужен пароль.
    if (static_cast<uint32_t>(client) == static_cast<uint32_t>(WiFi.gatewayIP())) return false;
    if (mask == 0) return false;  // маска 0.0.0.0 — «весь интернет», так не считаем
    return (static_cast<uint32_t>(client) & mask) == (static_cast<uint32_t>(WiFi.localIP()) & mask);
}

// Для POST: пароль и «свой» сайт. false — ответ уже отправлен.
static bool authorizedPost() {
    if (!sameOrigin()) {
        Serial.println("Веб: отклонён запрос с чужого сайта");
        s_server.send(403, "text/plain; charset=utf-8",
                      t("Запрос с чужого сайта отклонён", "Request from another site rejected"));
        return false;
    }
    return authorized();
}

// --- Страницы -------------------------------------------------------------------------

static void handleRoot() {
    // Показания: в домашней сети без пароля, из другой — с паролем.
    if (!sameNetwork() && !authorized()) return;
    const state::Snapshot s = state::get();
    String h = pageStart("AegisDesk", true);

    cardStart(h, t("Воздух", "Air"));
    h += F("<p class='big ");
    h += levelClass(s.airResult.overall);
    h += "'>";
    h += levelText(s.airResult.overall);
    h += "</p><p>";
    h += i18n::en() ? air_quality::adviceEn(s.airResult) : s.airResult.advice;
    h += F("</p><table>");
    row(h, "CO₂, ppm", num(s.air.co2Ppm, 0));
    row(h, t("PM2.5, мкг/м³", "PM2.5, µg/m³"), num(s.air.pm25, 1));
    row(h, t("Температура, °C", "Temperature, °C"), num(s.air.temperatureC, 1));
    row(h, t("Влажность, %", "Humidity, %"), num(s.air.humidityPct, 0));
    row(h, "VOC / NOx", num(s.air.vocIndex, 0) + " / " + num(s.air.noxIndex, 0));
    h += F("</table>");
    cardEnd(h);

    cardStart(h, t("Радиация", "Radiation"));
    h += F("<table>");
    row(h, t("Сейчас, мкР/ч", "Now, µR/h"),
        (s.radAlarm ? String("<b class='bad'>") + t("ТРЕВОГА", "ALARM") + "</b> " : String()) +
            num(s.radDynamic, 1));
    row(h, t("Свой фон / порог", "Background / threshold"),
        num(s.radBaseline, 1) + " / " + num(s.radThreshold, 1));
    if (!s.radTubeOk) {
        row(h, t("Счётчик", "Counter"),
            String("<b class='bad'>") + (s.hasRadsens ? t("нет импульсов 15 мин", "no pulses for 15 min")
                                                      : t("RadSens не отвечает", "RadSens does not answer")) + "</b>");
    }
    h += F("</table>");
    cardEnd(h);

    if (s.weather.valid) {
        cardStart(h, t("Погода", "Weather"));
        h += F("<table>");
        row(h, esc(s.weather.city).c_str(),
            String(s.weather.tempC, 0) + " °C, " + esc(s.weather.description));
        row(h, t("Ветер", "Wind"), num(s.weather.windMs, 1) + t(" м/с ", " m/s ") +
                                       (i18n::en() ? "" : net_data::windDirection(s.weather.windDeg)));
        h += F("</table>");
        cardEnd(h);
    }

    if (s.crypto.valid || s.currency.valid) {
        cardStart(h, t("Рынки", "Markets"));
        h += F("<table>");
        for (const net_data::Coin& c : s.crypto.coins) {
            if (!isnan(c.priceUsd)) {
                const float ch = c.change24hPct;
                row(h, c.symbol, "$" + String(c.priceUsd, c.priceUsd < 10 ? 4 : 0) + " <span class='" +
                                     (isnan(ch) ? "muted" : ch >= 0 ? "good" : "bad") + "'>" +
                                     num(ch, 1) + "%</span>");
            }
        }
        if (s.currency.valid) {
            row(h, "USD / EUR / RUB, ₸", num(s.currency.usdKzt, 2) + " / " +
                                            num(s.currency.eurKzt, 2) + " / " +
                                            num(s.currency.rubKzt, 2));
        }
        h += F("</table>");
        cardEnd(h);
    }

    // Радио: кнопки-формы POST /radio, нужен пароль страницы
    // (иначе чужое устройство или сайт мог бы включить музыку ночью).
    cardStart(h, t("Радио", "Radio"));
    h += F("<form method='post' action='/radio' class='inline'>");
    if (s.radioIndex >= 0) {
        h += t("Играет: <b>", "Playing: <b>");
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
        h += "<button name='n' value='";
        h += i + 1;
        h += "'>";
        h += esc(name);
        h += "</button> ";
    }
    h += "<br><button name='off' value='1'>";
    h += t("Выключить", "Stop");
    h += "</button> ";
    h += t("Громкость ", "Volume ");
    h += s.volume;
    h += ": <button name='vol' value='-2'>";
    h += t("тише", "quieter");
    h += "</button> <button name='vol' value='2'>";
    h += t("громче", "louder");
    h += "</button></form>";
    cardEnd(h);
    // Последнюю голосовую фразу здесь не показываем: страница открыта без пароля,
    // а это то, что сказали в комнате.

    // Камера: ссылка на порт 81 (там свои проверки: только своя сеть и пароль).
    cardStart(h, t("Камера", "Camera"));
    if (s.camSwitchOn && s.wifiConnected) {
        h += "<a href='http://";
        h += s.ip;
        h += ":";
        h += cam_stream::PORT;
        h += "/'>";
        h += t("Смотреть видео</a> (только из домашней сети или VPN, логин admin)",
               "Watch video</a> (home network or VPN only, login admin)");
    } else {
        h += t("Выключена (тумблер или Настройки → Камера и микрофон)",
               "Off (switch or Settings → Camera and microphone)");
    }
    cardEnd(h);

    cardStart(h, t("Устройство", "Device"));
    h += F("<table>");
    row(h, "Wi-Fi", s.wifiConnected ? String(s.wifiRssi) + t(" дБм, ", " dBm, ") + s.ip
                                    : String(t("нет", "none")));
    row(h, t("Питание", "Power"), s.usbPower ? "USB" : t("аккумулятор", "battery"));
    row(h, t("Работает", "Uptime"), String(millis() / 3600000UL) + t(" ч ", " h ") +
                                        String(millis() / 60000UL % 60) + t(" мин", " min"));
    row(h, t("Память SRAM / PSRAM, КБ", "Memory SRAM / PSRAM, KB"),
        String(ESP.getFreeHeap() / 1024) + " / " + String(ESP.getFreePsram() / 1024));
    h += F("</table>");
    cardEnd(h);
    h += "<p class='muted'><a href='/wake'>";
    h += t("Слово-активатор", "Wake word");
    h += "</a> &nbsp; <a href='/update'>";
    h += t("Обновить прошивку", "Firmware update");
    h += "</a> &nbsp; <a href='/backup'>";
    h += t("Копия настроек", "Settings backup");
    h += F("</a> &nbsp; <a href='/api/state'>JSON</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// Подписи полей формы на двух языках. Порядок — как в core/settings.
// Новая настройка: строка в core/settings и строка здесь.
struct FieldLabel {
    const char* name;
    const char* ru;
    const char* en;
};
static const FieldLabel FIELD_LABELS[] = {
    {"ssid", "Имя сети Wi-Fi (2,4 ГГц)", "Wi-Fi network name (2.4 GHz)"},
    {"pass", "Пароль Wi-Fi", "Wi-Fi password"},
    {"owm", "Ключ OpenWeatherMap", "OpenWeatherMap key"},
    {"city", "Город для погоды (Petropavlovsk,KZ)", "Weather city (Petropavlovsk,KZ)"},
    {"cmc", "Ключ CoinMarketCap", "CoinMarketCap key"},
    {"tz", "Часовой пояс POSIX (UTC+5 = &lt;+05&gt;-5)", "POSIX time zone (UTC+5 = &lt;+05&gt;-5)"},
    {"tg", "Токен Telegram-бота (от @BotFather)", "Telegram bot token (from @BotFather)"},
    {"chat", "ID чата Telegram", "Telegram chat ID"},
    {"report", "Ежедневная сводка, час 0–23 (пусто — нет)", "Daily report hour 0–23 (empty = none)"},
    {"webpass", "Пароль этой страницы (логин admin)", "This page's password (login admin)"},
    {"voice", "Сервер голоса (http://192.168.1.10:8765)", "Voice server (http://192.168.1.10:8765)"},
    {"vkey", "Ключ сервера голоса (как AEGIS_KEY на сервере)", "Voice server key (same as AEGIS_KEY)"},
    {"vca", "Сертификат сервера голоса для https:// — вставь файл .pem целиком (пусто — обычные сертификаты)",
     "Voice server certificate for https:// — paste the whole .pem file (empty = public certificates)"},
    {"vol", "Громкость 0–21", "Volume 0–21"},
    {"radio", "Свои станции: Имя|адрес;Имя|адрес (пусто — встроенные)",
     "Own stations: Name|url;Name|url (empty = built-in)"},
    {"wake", "Слово-активатор: 0 — выключен, пусто — включён (модель — на странице /wake)",
     "Wake word: 0 = off, empty = on (model on the /wake page)"},
    {"wakecut", "Порог своего слова 0.5–0.99: срабатывает от чужих слов — выше, не слышит — ниже (пусто = 0.90)",
     "Own wake word threshold 0.5–0.99: false triggers = higher, misses = lower (empty = 0.90)"},
    {"night", "Ночной режим: часы ночи, например 23-7 (пусто — выключен)",
     "Night mode hours, e.g. 23-7 (empty = off)"},
    {"nightbri", "Яркость экрана ночью 1–255 (пусто = 8)", "Night screen brightness 1–255 (empty = 8)"},
    {"bri", "Яркость экрана днём 1–255 (пусто = 200)", "Day screen brightness 1–255 (empty = 200)"},
    {"leds", "Адресная лента: число светодиодов до 60 (пусто — выключена)",
     "LED strip: number of LEDs up to 60 (empty = off)"},
    {"ledbri", "Яркость ленты 1–255 (пусто = 64)", "LED strip brightness 1–255 (empty = 64)"},
    {"co2asc", "Автокалибровка CO₂: 0 — выключить (если не проветриваешь неделями), пусто — включена",
     "CO₂ auto calibration: 0 = off (if the room is never aired), empty = on"},
    {"quiet", "Тихие часы бота, например 23-8: CO₂ и пыль ночью не присылать",
     "Bot quiet hours, e.g. 23-8: no CO₂/dust messages at night"},
    {"alarm", "Будильник, например 7:00 (пусто — выключен)", "Alarm, e.g. 7:00 (empty = off)"},
    {"alarmdays", "Дни будильника: 12345 — будни, 67 — выходные, пусто — каждый день",
     "Alarm days: 12345 = weekdays, 67 = weekend, empty = every day"},
    {"alarmst", "Станция будильника: номер в списке радио (пусто = 1)",
     "Alarm station: number in the radio list (empty = 1)"},
    {"lang", "Язык: ru или en (пусто = ru)", "Language: ru or en (empty = ru)"},
    {"cam", "Камера без тумблера: 1 — разрешена, пусто — выключена", "Camera without switch: 1 = allowed, empty = off"},
    {"dim", "Притушить экран через N минут без касаний (0 — никогда, пусто = 2)",
     "Dim the screen after N minutes without touch (0 = never, empty = 2)"},
    {"dimbri", "Яркость притушенного экрана 1–255 (пусто = 20)", "Dimmed screen brightness 1–255 (empty = 20)"},
    {"co2warn", "Тревога CO₂ выше, ppm (пусто = 1200)", "CO₂ alert above, ppm (empty = 1200)"},
    {"pmwarn", "Тревога PM2.5 выше, мкг/м³ (пусто = 35)", "PM2.5 alert above, µg/m³ (empty = 35)"},
    {"radmin", "Порог радиации не ниже, мкР/ч (пусто = 30)", "Radiation threshold at least, µR/h (empty = 30)"},
    {"away", "Нет дома: 1 — тревоги срочно и со снимком камеры", "Away: 1 = alerts urgent and with a camera photo"},
    {"ota", "Адрес прошивки для обновления (пусто — релизы GitHub)", "Firmware address for updates (empty = GitHub releases)"},
    {"mic", "Микрофон без тумблера: 0 — выключен, пусто — разрешён", "Microphone without switch: 0 = off, empty = allowed"},
};

static const char* fieldLabel(const char* name) {
    for (const FieldLabel& f : FIELD_LABELS) {
        if (!strcmp(name, f.name)) return t(f.ru, f.en);
    }
    return name;
}

// Строка как литерал JavaScript в кавычках («"», «\\» и переводы строк экранированы).
// JSON-строка — это и есть правильная строка JS.
static String jsString(const char* text) {
    String out;
    JsonDocument doc;
    doc.set(text);
    serializeJson(doc, out);
    out.replace("</", "<\\/");  // чтобы «</script>» в тексте не закрыл скрипт
    return out;
}

static void handleSettingsGet() {
    if (!authorized()) return;
    String h = pageStart(t("Настройки AegisDesk", "AegisDesk settings"));
    h += t("<h1>Настройки</h1>", "<h1>Settings</h1>");
    h += F("<div class='card'><form method='post' action='/settings'>");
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
            h += value.length() > 0 ? t("задано — пусто оставит как есть", "set — empty keeps it")
                                    : t("не задано", "not set");
            h += "'>";
        } else {
            h += "' value='";
            h += esc(value);
            h += "'>";
        }
    }
    h += "<button type='submit'>";
    h += t("Сохранить", "Save");
    h += "</button></form></div><p class='muted'>";
    h += t("Пустое поле — оставить как было. «-» — очистить. "
           "Wi-Fi и ключи применяются сразу, без перезагрузки. "
           "Wi‑Fi, время и язык можно поменять и на самих часах: Настройки.",
           "Empty field = keep as is. \"-\" = clear. Wi-Fi and keys apply at once, no reboot. "
           "Wi‑Fi, time and language can also be changed on the clock: Settings.");
    h += F("</p>");
    // Поиск радиостанций в открытом каталоге radio-browser.info. Запрос делает
    // браузер, не часы: плата получает только готовую пару «имя|адрес» в поле
    // radio, когда нажмёшь «Сохранить». Каталог разрешает запросы с любых
    // страниц (заголовок Access-Control-Allow-Origin: *).
    h += t("<div class='card'><h2>Найти радиостанцию</h2>"
           "<form class='inline' onsubmit='rs();return false'><input id='rq' placeholder='название, например: jazz'>"
           "<button type='submit'>Найти</button></form><div id='rr'></div>"
           "<p class='muted'>«Добавить» дописывает станцию в поле radio выше, затем нажми «Сохранить». "
           "Часы играют MP3 и AAC. Всего до 12 станций.</p></div>",
           "<div class='card'><h2>Find a radio station</h2>"
           "<form class='inline' onsubmit='rs();return false'><input id='rq' placeholder='name, e.g. jazz'>"
           "<button type='submit'>Search</button></form><div id='rr'></div>"
           "<p class='muted'>“Add” appends the station to the radio field above, then press “Save”. "
           "The clock plays MP3 and AAC. Up to 12 stations.</p></div>");
    h += "<script>const DEF=";
    h += jsString(audio_dsp::DEFAULT_STATIONS);
    h += t(";const RL={add:'Добавить',none:'Ничего не найдено',fail:'Каталог не ответил',full:'Уже 12 станций',"
           "done:'Добавлено, нажми «Сохранить»'};",
           ";const RL={add:'Add',none:'Nothing found',fail:'The catalogue did not answer',full:'Already 12 stations',"
           "done:'Added, press “Save”'};");
    h += F("let RS=[];"
           "function rs(){const q=document.getElementById('rq').value.trim(),o=document.getElementById('rr');"
           "if(!q)return;o.textContent='...';"
           "const u=s=>'https://'+s+'.api.radio-browser.info/json/stations/byname/'+encodeURIComponent(q)+"
           "'?limit=15&hidebroken=true&order=votes&reverse=true';"
           "fetch(u('de1')).catch(()=>fetch(u('fi1'))).then(r=>r.json()).then(a=>{"
           "RS=a.filter(x=>x.url_resolved&&x.url_resolved.length<160&&!/[;|]/.test(x.url_resolved)"
           "&&/^https?:/.test(x.url_resolved));"
           "if(!RS.length){o.textContent=RL.none;return}"
           "o.innerHTML=RS.map((x,i)=>`<p>${x.name.replace(/[<>&]/g,'').trim().slice(0,60)} "
           "<span class='muted'>${(x.codec||'').replace(/[<>&]/g,'')} ${x.bitrate||''} "
           "${(x.countrycode||'').replace(/[<>&]/g,'')}</span> "
           "<button type='button' onclick='ra(${i})'>${RL.add}</button></p>`).join('')})"
           ".catch(()=>o.textContent=RL.fail)}"
           "function ra(i){const f=document.querySelector(\"input[name='radio']\");"
           "let v=f.value.trim();if(!v)v=DEF;"
           "if(v.split(';').filter(x=>x).length>=12){alert(RL.full);return}"
           "const n=RS[i].name.replace(/[;|<>]/g,' ').trim().slice(0,31);"
           "f.value=v+(v.endsWith(';')?'':';')+n+'|'+RS[i].url_resolved;alert(RL.done)}"
           "</script></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleSettingsPost() {
    if (!authorizedPost()) return;
    int changed = 0;
    String rejected;  // что не сохранили и почему
    for (int i = 0; i < settings::fieldCount(); ++i) {
        const char* name = settings::fieldName(i);
        if (!s_server.hasArg(name)) continue;
        String v = s_server.arg(name);
        v.trim();
        if (v.length() == 0) continue;     // пусто — не трогаем
        if (v == "-") v = "";              // «-» — очистить
        if (v == settings::fieldValue(i)) continue;
        const char* why = "";
        if (!settings::acceptable(name, v, why)) {
            rejected += "<br>";
            rejected += esc(fieldLabel(name));
            rejected += ": ";
            rejected += t(why, "the page password must be at least 8 characters");
            continue;
        }
        settings::set(name, v);
        Serial.printf("Веб: изменена настройка %s\n", name);  // значение в лог не пишем
        ++changed;
    }
    String h = pageStart(t("Сохранено", "Saved"));
    h += t("<h1>Сохранено</h1><div class='card'>Изменено настроек: ",
           "<h1>Saved</h1><div class='card'>Settings changed: ");
    h += changed;
    if (rejected.length() > 0) {
        h += "<p class='bad'>";
        h += t("Не сохранено:", "Not saved:");
        h += rejected;
        h += "</p>";
    }
    h += "</div><p><a href='/settings'>";
    h += t("← К настройкам", "← Back to settings");
    h += F("</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// --- Слово-активатор: своя модель ------------------------------------------------

// Пароль верный — без отправки ответа (во время загрузки файла ответ ещё рано слать).
static bool credentialsOk() {
    if (!sameOrigin()) return false;
    const state::Snapshot s = state::get();
    if (s.apActive && s_server.client().localIP() == WiFi.softAPIP()) return true;
    const String pass = settings::get().webPass;
    if (pass.length() == 0 || web_auth::lockedSeconds(clientIp()) > 0) return false;
    const bool ok = s_server.authenticate("admin", pass.c_str());
    if (ok || s_server.hasHeader("Authorization")) web_auth::report(clientIp(), ok);
    return ok;
}

static void handleWakeGet() {
    if (!authorized()) return;
    char name[64];
    wake_word::modelName(name, sizeof(name));
    String h = pageStart(t("Слово-активатор", "Wake word"));
    h += t("<h1>Слово-активатор</h1><div class='card'>Сейчас слушаю: <b>",
           "<h1>Wake word</h1><div class='card'>Listening for: <b>");
    h += esc(name);
    h += F("</b><form method='post' action='/wake' enctype='multipart/form-data'><label>");
    h += t("Своя модель microWakeWord (файл .tflite, до 512 КБ)", "Own microWakeWord model (.tflite, up to 512 KB)");
    h += F("</label><input type='file' name='model' accept='.tflite'><button type='submit'>");
    h += t("Загрузить", "Upload");
    h += F("</button></form><form method='post' action='/wake?remove=1'><button type='submit'>");
    h += t("Удалить свою, вернуть «Hey Jarvis»", "Remove own, back to \"Hey Jarvis\"");
    h += "</button></form></div><p class='muted'>";
    h += t("Сейчас слово — «Hey Jarvis». Как обучить своё — docs/wake_word_training.md "
           "в репозитории. Порог — настройка wakecut.",
           "How to train your own word — docs/wake_word_training.md in the repository. "
           "Threshold — the wakecut setting.");
    h += F("</p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static bool s_wakeUploadAuth = false;
static bool s_wakeUploadOk = false;
static char s_wakeUploadErr[96] = "";

// Файл приходит кусками по ~1,4 КБ: сразу пишем во флеш, в памяти не держим.
static void handleWakeUpload() {
    HTTPUpload& up = s_server.upload();
    if (up.status == UPLOAD_FILE_START) {
        s_wakeUploadAuth = credentialsOk();
        s_wakeUploadOk = s_wakeUploadAuth && wake_word::uploadBegin();
        snprintf(s_wakeUploadErr, sizeof(s_wakeUploadErr), "%s",
                 s_wakeUploadAuth ? "Не удалось начать запись" : "");
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (s_wakeUploadOk) s_wakeUploadOk = wake_word::uploadWrite(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        if (s_wakeUploadAuth) {
            s_wakeUploadOk = wake_word::uploadEnd(up.filename.c_str(), s_wakeUploadErr,
                                                  sizeof(s_wakeUploadErr));
        }
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (s_wakeUploadAuth) wake_word::uploadAbort();
        s_wakeUploadOk = false;
        snprintf(s_wakeUploadErr, sizeof(s_wakeUploadErr), "Загрузка прервалась");
    }
}

static void handleWakePost() {
    if (!authorizedPost()) return;
    String h = pageStart(t("Слово-активатор", "Wake word"));
    if (s_server.hasArg("remove")) {
        wake_word::removeCustom();
        h += t("<h1>Своя модель удалена</h1><p>Снова слушаю «Hey Jarvis».</p>",
               "<h1>Own model removed</h1><p>Listening for \"Hey Jarvis\" again.</p>");
    } else if (s_wakeUploadOk) {
        h += t("<h1>Модель загружена</h1><p>Через пару секунд часы начнут слушать новое слово. "
               "Если в логе «не модель microWakeWord» — вернётся запасная.</p>",
               "<h1>Model uploaded</h1><p>In a few seconds the clock listens for the new word. "
               "If the log says it is not a microWakeWord model, the default comes back.</p>");
    } else {
        h += t("<h1>Не загрузилось</h1><p>", "<h1>Upload failed</h1><p>");
        h += esc(s_wakeUploadErr[0] ? s_wakeUploadErr : t("Файл не выбран", "No file chosen"));
        h += "</p>";
    }
    s_wakeUploadOk = false;
    s_wakeUploadErr[0] = '\0';
    h += "<p><a href='/wake'>";
    h += t("← Назад", "← Back");
    h += F("</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// --- Обновление прошивки по Wi-Fi --------------------------------------------------
// Файл firmware.bin из .pio/build/aegisdesk/ пишется в свободный раздел
// app0/app1. Если запись не дошла до конца или файл битый — плата остаётся
// на старой прошивке. Только с паролем страницы настроек.

static bool s_otaAuth = false;
static bool s_otaOk = false;

static void handleUpdateGet() {
    if (!authorized()) return;
    String h = pageStart(t("Обновление прошивки", "Firmware update"));
    h += t("<h1>Обновление прошивки</h1><div class='card'>"
           "Файл: <b>.pio/build/aegisdesk/firmware.bin</b> (после Build в PlatformIO). "
           "Запись ~30 с, потом часы перезагрузятся сами. Если таблица разделов менялась "
           "(сказано в инструкции этапа) — шить только через USB.",
           "<h1>Firmware update</h1><div class='card'>"
           "File: <b>.pio/build/aegisdesk/firmware.bin</b> (after Build in PlatformIO). "
           "Writing takes ~30 s, then the clock restarts. If the partition table changed "
           "(the stage notes say so) — flash over USB only.");
    h += F("<form method='post' action='/update' enctype='multipart/form-data'>"
           "<input type='file' name='firmware' accept='.bin'><button type='submit'>");
    h += t("Обновить", "Update");
    h += F("</button></form></div>");
    // Вариант без файла: последний релиз с GitHub (services/ota_github).
    h += t("<div class='card'><b>С GitHub</b><br>Установлена: ", "<div class='card'><b>From GitHub</b><br>Installed: ");
    h += esc(AEGIS_VERSION);
    const state::Snapshot s = state::get();
    if (s.otaStatus[0]) {
        h += F("<br>");
        h += esc(s.otaStatus);
    }
    h += F("<form method='post' action='/update-gh'><button name='do' value='check'>");
    h += t("Проверить", "Check");
    h += F("</button>");
    if (ota_github::updateAvailable()) {
        h += F(" <button name='do' value='install'>");
        h += t("Установить", "Install");
        h += F("</button>");
    }
    h += F("</form>");
    h += t("Итог появится через несколько секунд — обнови страницу.", "The result appears in a few seconds — reload the page.");
    h += F("</div></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleUpdateGh() {
    if (!authorizedPost()) return;
    if (s_server.arg("do") == "install") {
        ota_github::install();
    } else {
        ota_github::check();
    }
    s_server.sendHeader("Location", "/update");
    s_server.send(303);
}

static void handleUpdateUpload() {
    HTTPUpload& up = s_server.upload();
    if (up.status == UPLOAD_FILE_START) {
        s_otaAuth = credentialsOk();
        s_otaOk = s_otaAuth && Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
        if (s_otaOk) Serial.printf("Обновление: принимаю %s\n", up.filename.c_str());
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (s_otaOk && Update.write(up.buf, up.currentSize) != up.currentSize) {
            s_otaOk = false;
        }
    } else if (up.status == UPLOAD_FILE_END) {
        // end(true): проверить файл и сделать новый раздел загрузочным.
        if (s_otaOk) s_otaOk = Update.end(true);
        if (s_otaAuth && !s_otaOk) {
            Serial.printf("Обновление: ошибка %s\n", Update.errorString());
            Update.abort();
        }
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        if (s_otaAuth) Update.abort();
        s_otaOk = false;
    }
}

static void handleUpdatePost() {
    if (!authorizedPost()) return;
    String h = pageStart(t("Обновление прошивки", "Firmware update"));
    if (s_otaOk) {
        h += t("<h1>Готово</h1><p>Перезагружаюсь. Через 20–30 с обнови главную страницу.</p>",
               "<h1>Done</h1><p>Restarting. Reload the home page in 20–30 s.</p>");
        h += F("</body></html>");
        s_server.send(200, "text/html; charset=utf-8", h);
        Serial.println("Обновление: успешно, перезагрузка");
        delay(1500);  // дать странице уйти в браузер
        rollback::expectNewFirmware();
        restart::now();
    }
    h += t("<h1>Не получилось</h1><p>Старая прошивка осталась. Причина: ",
           "<h1>Failed</h1><p>The old firmware stays. Reason: ");
    h += esc(Update.errorString());
    h += "</p><p><a href='/update'>";
    h += t("← Назад", "← Back");
    h += F("</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// --- Копия настроек ---------------------------------------------------------------
// Перед стиранием флеша (erase) или для второго экземпляра: настройки текстом
// «имя=значение», по строке. Пароли и ключи (секретные поля) и сеть Wi‑Fi
// не выгружаются и не принимаются: копия безопасна в заметках и почте,
// а чужая сеть без пароля не отключит часы от интернета.
static bool backupField(int i) {
    // ota — тоже нет: чужая «копия настроек» могла бы незаметно подменить адрес,
    // откуда часы берут прошивку.
    const char* name = settings::fieldName(i);
    return !settings::fieldSecret(i) && strcmp(name, "ssid") != 0 && strcmp(name, "ota") != 0;
}

static String backupText() {
    String out;
    for (int i = 0; i < settings::fieldCount(); ++i) {
        if (!backupField(i)) continue;
        const String v = settings::fieldValue(i);
        if (v.length() == 0) continue;
        out += settings::fieldName(i);
        out += '=';
        out += v;
        out += '\n';
    }
    return out;
}

static void handleBackupGet() {
    if (!authorized()) return;
    if (s_server.hasArg("download")) {
        s_server.sendHeader("Content-Disposition", "attachment; filename=\"aegisdesk_settings.txt\"");
        s_server.send(200, "text/plain; charset=utf-8", backupText());
        return;
    }
    String h = pageStart(t("Копия настроек", "Settings backup"));
    h += t("<h1>Копия настроек</h1><div class='card'>Без паролей, ключей и сети Wi‑Fi — их задать заново. "
           "<a href='/backup?download=1'>Скачать файлом</a></div>",
           "<h1>Settings backup</h1><div class='card'>Without passwords, keys and the Wi‑Fi network — set "
           "those again. <a href='/backup?download=1'>Download as a file</a></div>");
    h += t("<div class='card'><b>Восстановить</b>: вставь строки «имя=значение» и нажми кнопку. "
           "Неизвестные и секретные строки пропускаются.",
           "<div class='card'><b>Restore</b>: paste \"name=value\" lines and press the button. "
           "Unknown and secret lines are skipped.");
    h += F("<form method='post' action='/backup'><textarea name='text' rows='14' style='width:100%'>");
    h += esc(backupText());
    h += F("</textarea><button type='submit'>");
    h += t("Восстановить", "Restore");
    h += F("</button></form></div></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleBackupPost() {
    if (!authorizedPost()) return;
    const String text = s_server.arg("text");
    int applied = 0, skipped = 0;
    int start = 0;
    while (start < static_cast<int>(text.length())) {
        int end = text.indexOf('\n', start);
        if (end < 0) end = text.length();
        String line = text.substring(start, end);
        start = end + 1;
        line.trim();
        const int eq = line.indexOf('=');
        if (line.length() == 0 || line[0] == '#' || eq <= 0) continue;
        const String name = line.substring(0, eq);
        const String value = line.substring(eq + 1);
        int idx = -1;
        for (int i = 0; i < settings::fieldCount(); ++i) {
            if (name == settings::fieldName(i)) idx = i;
        }
        const char* why = nullptr;
        if (idx < 0 || !backupField(idx) || !settings::acceptable(name, value, why) || !settings::set(name, value)) {
            ++skipped;
            continue;
        }
        ++applied;
    }
    Serial.printf("Веб: восстановлено настроек %d, пропущено %d\n", applied, skipped);
    String h = pageStart(t("Копия настроек", "Settings backup"));
    h += t("<h1>Готово</h1><p>Применено: ", "<h1>Done</h1><p>Applied: ");
    h += applied;
    h += t(", пропущено: ", ", skipped: ");
    h += skipped;
    h += F("</p><p><a href='/settings'>");
    h += t("К настройкам", "To settings");
    h += F("</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// --- История и графики ------------------------------------------------------------
// Графики рисует браузер (SVG, без внешних библиотек и интернета) по данным
// /api/history. Часы только отдают числа.

// История закрыта паролем: неделя CO₂ по 5 минут показывает, когда дома
// никого нет (разбор 15.12).
static void handleHistoryPage() {
    if (!authorized()) return;
    String h = pageStart(t("История", "History"));
    // Подписи для скрипта графиков: на выбранном языке.
    h += t("<h1>История показаний</h1>"
           "<form class='inline'><button type='button' onclick='load(24)'>Сутки</button>"
           "<button type='button' onclick='load(72)'>3 дня</button>"
           "<button type='button' onclick='load(168)'>Неделя</button>"
           " <a href='/history.csv'>Скачать таблицей (CSV, неделя)</a>"
           " &nbsp; <a href='/days.csv'>Архив по дням (CSV, год)</a></form>"
           "<div id='c'>Загружаю...</div>"
           "<script>const L={none:'Истории пока нет: точка пишется раз в 5 минут, нужно точное время.',"
           "fail:'Не загрузилось',loc:'ru-RU'};"
           "const M=[['co2','CO₂, ppm','#2EC4B6',[800,1200]],['pm25','PM2.5, мкг/м³','#FFB020',[15,35]],"
           "['temp','Температура, °C','#FF7A7A',[]],['rh','Влажность, %','#6CB8FF',[]],"
           "['voc','VOC, индекс','#C99BFF',[150,250]],['rad','Радиация, мкР/ч','#3DDC84',[]]];</script>",
           "<h1>Sensor history</h1>"
           "<form class='inline'><button type='button' onclick='load(24)'>Day</button>"
           "<button type='button' onclick='load(72)'>3 days</button>"
           "<button type='button' onclick='load(168)'>Week</button>"
           " <a href='/history.csv'>Download as a table (CSV, week)</a>"
           " &nbsp; <a href='/days.csv'>Daily archive (CSV, year)</a></form>"
           "<div id='c'>Loading...</div>"
           "<script>const L={none:'No history yet: a point is saved every 5 minutes once the time is set.',"
           "fail:'Failed to load',loc:'en-GB'};"
           "const M=[['co2','CO₂, ppm','#2EC4B6',[800,1200]],['pm25','PM2.5, µg/m³','#FFB020',[15,35]],"
           "['temp','Temperature, °C','#FF7A7A',[]],['rh','Humidity, %','#6CB8FF',[]],"
           "['voc','VOC, index','#C99BFF',[150,250]],['rad','Radiation, µR/h','#3DDC84',[]]];</script>");
    h += F("<script>"
           "function fmt(t){const d=new Date(t*1000);return d.toLocaleString(L.loc,"
           "{day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'})}"
           "function chart(d,k,name,col,lines){const v=d[k];if(!v||v.every(x=>x===null))return '';"
           "const W=600,H=160,P=34;let lo=Infinity,hi=-Infinity;"
           "v.forEach(x=>{if(x!==null){lo=Math.min(lo,x);hi=Math.max(hi,x)}});"
           "if(hi-lo<1){hi+=1;lo-=1}const X=i=>P+(W-P-4)*i/Math.max(1,v.length-1),"
           "Y=y=>H-16-(H-24)*(y-lo)/(hi-lo);let path='',pen=false;"
           "v.forEach((x,i)=>{if(x===null){pen=false;return}"
           "path+=(pen?'L':'M')+X(i).toFixed(1)+' '+Y(x).toFixed(1);pen=true});"
           "let g='';lines.forEach(l=>{if(l>lo&&l<hi)g+=`<line x1='${P}' x2='${W}' y1='${Y(l)}' y2='${Y(l)}' "
           "stroke='#3A4554' stroke-dasharray='4'/>`});"
           "const last=[...v].reverse().find(x=>x!==null);"
           "return `<div class='card'><h2>${name}: ${last}</h2><svg viewBox='0 0 ${W} ${H}' style='width:100%'>"
           "<text x='0' y='12' fill='#8A96A3' font-size='11'>${hi}</text>"
           "<text x='0' y='${H-16}' fill='#8A96A3' font-size='11'>${lo}</text>"
           "<text x='${P}' y='${H-2}' fill='#8A96A3' font-size='11'>${fmt(d.t0)}</text>"
           "<text x='${W}' y='${H-2}' fill='#8A96A3' font-size='11' text-anchor='end'>"
           "${fmt(d.t0+(v.length-1)*d.step)}</text>${g}"
           "<path d='${path}' fill='none' stroke='${col}' stroke-width='2'/></svg></div>`}"
           "function load(h){fetch('/api/history?h='+h).then(r=>r.json()).then(d=>{"
           "document.getElementById('c').innerHTML=d.n?M.map(m=>chart(d,...m)).join(''):"
           "'<p>'+L.none+'</p>'})"
           ".catch(()=>document.getElementById('c').textContent=L.fail)}"
           "load(24);</script></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleHistoryCsv() {
    if (!authorized()) return;
    uint32_t hours = s_server.hasArg("h") ? s_server.arg("h").toInt() : 168;
    if (hours < 1 || hours > 168) hours = 168;
    history_log::sendCsv(s_server, hours, !i18n::en());
}

static void handleDaysCsv() {
    if (!authorized()) return;
    history_log::sendDaysCsv(s_server, !i18n::en());
}

static void handleHistoryApi() {
    if (!authorized()) return;
    uint32_t hours = s_server.hasArg("h") ? s_server.arg("h").toInt() : 24;
    if (hours < 1 || hours > 168) hours = 24;
    history_log::sendJson(s_server, hours);
}

// Ключ сервера голоса (заголовок X-Key = настройка vkey): серверу нужны
// показания для ответов, а пароль веба ему знать незачем. Сравнение без
// раннего выхода: время ответа не подсказывает, сколько символов совпало.
static bool voiceKeyOk() {
    const String want = settings::get().voiceKey;
    const String got = s_server.header("X-Key");
    return want.length() >= 8 && login_guard::sameSecret(want.c_str(), got.c_str());
}

// JSON без секретов: показания и состояние. Из другой сети — только с паролем
// веба или ключом сервера голоса: показания (CO₂ по часам) выдают, есть ли
// кто дома (ревью PR 2). В домашней сети — как главная, без пароля.
static void handleApiState() {
    if (!sameNetwork() && !voiceKeyOk() && !authorized()) return;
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
    rad["tubeOk"] = s.radTubeOk;
    rad["present"] = s.hasRadsens;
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
    dev["telegram_token_bad"] = s.tgTokenBad;
    dev["telegram_dropped"] = s.tgDropped;
    JsonObject cmc = doc["coinmarketcap"].to<JsonObject>();
    cmc["requests_day"] = s.cmcDay;
    cmc["requests_month"] = s.cmcMonth;
    JsonObject snd = doc["sound"].to<JsonObject>();
    snd["volume"] = s.volume;
    snd["station"] = s.radioIndex >= 0 ? s.radioName : "";
    snd["title"] = s.streamTitle;
    // Фразы голосового вопроса не отдаём: их не должен видеть сервер голоса другого прибора.

    String out;
    serializeJson(doc, out);
    s_server.send(200, "application/json; charset=utf-8", out);
}

static void handleRadio() {
    if (!authorizedPost()) return;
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

// Переключатель RU / EN в шапке. Без пароля: язык никому не вредит,
// но только со своей страницы (как и другие формы).
static void handleLang() {
    if (!sameOrigin()) {
        s_server.send(403, "text/plain; charset=utf-8", "Forbidden");
        return;
    }
    const String l = s_server.arg("l");
    if (l == "ru" || l == "en") settings::set("lang", l);
    // Вернуться на ту же страницу (Referer уже проверен sameOrigin).
    const String back = s_server.header("Referer");
    s_server.sendHeader("Location", back.length() > 0 ? back : String("/"));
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
    i18n::refresh();
    s_server.send(404, "text/plain; charset=utf-8", t("Нет такой страницы", "Page not found"));
}

static void taskBody(void*) {
    s_server.on("/", HTTP_GET, handleRoot);
    s_server.on("/settings", HTTP_GET, handleSettingsGet);
    s_server.on("/settings", HTTP_POST, handleSettingsPost);
    s_server.on("/api/state", HTTP_GET, handleApiState);
    s_server.on("/radio", HTTP_POST, handleRadio);
    s_server.on("/lang", HTTP_POST, handleLang);
    s_server.on("/wake", HTTP_GET, handleWakeGet);
    s_server.on("/history", HTTP_GET, handleHistoryPage);
    s_server.on("/api/history", HTTP_GET, handleHistoryApi);
    s_server.on("/history.csv", HTTP_GET, handleHistoryCsv);
    s_server.on("/days.csv", HTTP_GET, handleDaysCsv);
    s_server.on("/update", HTTP_GET, handleUpdateGet);
    s_server.on("/update-gh", HTTP_POST, handleUpdateGh);
    s_server.on("/backup", HTTP_GET, handleBackupGet);
    s_server.on("/backup", HTTP_POST, handleBackupPost);
    s_server.on("/update", HTTP_POST, handleUpdatePost, handleUpdateUpload);
    s_server.on("/wake", HTTP_POST, handleWakePost, handleWakeUpload);
    s_server.onNotFound(handleNotFound);
    // Заголовки для проверки «запрос со своей страницы» (sameOrigin)
    // и ключ сервера голоса для /api/state.
    static const char* headerKeys[] = {"Origin", "Referer", "X-Key"};
    s_server.collectHeaders(headerKeys, 3);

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
