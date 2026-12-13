// web_server.cpp — описание модуля в web_server.h

#include "web_server.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Update.h>
#include <WiFi.h>
#include <math.h>

#include "core/settings.h"
#include "core/state.h"
#include "net_data.h"
#include "services/audio.h"
#include "services/cam_stream.h"
#include "services/history_log.h"
#include "services/wake_word.h"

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
           ".inline button{margin:4px 4px 0 0;padding:6px 12px}"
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

// Для POST: пароль и «свой» сайт. false — ответ уже отправлен.
static bool authorizedPost() {
    if (!sameOrigin()) {
        Serial.println("Веб: отклонён запрос с чужого сайта");
        s_server.send(403, "text/plain; charset=utf-8", "Запрос с чужого сайта отклонён");
        return false;
    }
    return authorized();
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

    // Радио: кнопки-формы POST /radio, нужен пароль страницы
    // (иначе чужое устройство или сайт мог бы включить музыку ночью).
    h += F("<h2>Радио</h2><form method='post' action='/radio' class='inline'>");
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
        h += "<button name='n' value='";
        h += i + 1;
        h += "'>";
        h += esc(name);
        h += "</button> ";
    }
    h += F("<br><button name='off' value='1'>Выключить</button> Громкость ");
    h += s.volume;
    h += F(": <button name='vol' value='-2'>тише</button> <button name='vol' value='2'>громче</button>"
           "</form>");
    // Последнюю голосовую фразу здесь не показываем: страница открыта без пароля,
    // а это то, что сказали в комнате.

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
    h += F("</table><p><a href='/settings'>Настройки →</a> &nbsp; <a href='/wake'>Слово-активатор</a> &nbsp; "
           "<a href='/history'>Графики</a> &nbsp; "
           "<a href='/update'>Обновить прошивку</a> &nbsp; "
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
    if (!strcmp(name, "wake")) return "Слово-активатор: 0 — выключен, пусто — включён (модель — на странице /wake)";
    if (!strcmp(name, "wakecut")) return "Порог своего слова 0.5–0.99: срабатывает от чужих слов — выше, не слышит — ниже (пусто = 0.90)";
    if (!strcmp(name, "night")) return "Ночной режим: часы ночи, например 23-7 (пусто — выключен)";
    if (!strcmp(name, "nightbri")) return "Яркость экрана ночью 1–255 (пусто = 8)";
    if (!strcmp(name, "bri")) return "Яркость экрана днём 1–255 (пусто = 200)";
    if (!strcmp(name, "leds")) return "Адресная лента: число светодиодов до 60 (пусто — выключена)";
    if (!strcmp(name, "ledbri")) return "Яркость ленты 1–255 (пусто = 64)";
    if (!strcmp(name, "co2asc")) return "Автокалибровка CO₂: 0 — выключить (если не проветриваешь неделями), пусто — включена";
    if (!strcmp(name, "quiet")) return "Тихие часы бота, например 23-8: CO₂ и пыль ночью не присылать";
    if (!strcmp(name, "alarm")) return "Будильник, например 7:00 (пусто — выключен)";
    if (!strcmp(name, "alarmdays")) return "Дни будильника: 12345 — будни, 67 — выходные, пусто — каждый день";
    if (!strcmp(name, "alarmst")) return "Станция будильника: номер в списке радио (пусто = 1)";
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
    if (!authorizedPost()) return;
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

// --- Слово-активатор: своя модель ------------------------------------------------

// Пароль верный — без отправки ответа (во время загрузки файла ответ ещё рано слать).
static bool credentialsOk() {
    if (!sameOrigin()) return false;
    const state::Snapshot s = state::get();
    if (s.apActive && s_server.client().localIP() == WiFi.softAPIP()) return true;
    const String pass = settings::get().webPass;
    return pass.length() > 0 && s_server.authenticate("admin", pass.c_str());
}

static void handleWakeGet() {
    if (!authorized()) return;
    char name[64];
    wake_word::modelName(name, sizeof(name));
    String h = pageStart("Слово-активатор");
    h += F("<h1>Слово-активатор</h1><p>Сейчас слушаю: <b>");
    h += esc(name);
    h += F("</b></p><form method='post' action='/wake' enctype='multipart/form-data'>"
           "<label>Своя модель microWakeWord (файл .tflite, до 512 КБ)</label>"
           "<input type='file' name='model' accept='.tflite'>"
           "<button type='submit'>Загрузить</button></form>"
           "<form method='post' action='/wake?remove=1'><button type='submit'>"
           "Удалить свою, вернуть «Hey Jarvis»</button></form>"
           "<p class='muted'>Как обучить своё слово (например «Аркадий») — docs/wake_word_training.md "
           "в репозитории. Порог — настройка wakecut.</p>"
           "<p><a href='/'>← Назад</a></p></body></html>");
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
    String h = pageStart("Слово-активатор");
    if (s_server.hasArg("remove")) {
        wake_word::removeCustom();
        h += F("<h1>Своя модель удалена</h1><p>Снова слушаю «Hey Jarvis».</p>");
    } else if (s_wakeUploadOk) {
        h += F("<h1>Модель загружена</h1><p>Через пару секунд часы начнут слушать новое слово. "
               "Если в логе «не модель microWakeWord» — вернётся запасная.</p>");
    } else {
        h += F("<h1>Не загрузилось</h1><p>");
        h += esc(s_wakeUploadErr[0] ? s_wakeUploadErr : "Файл не выбран");
        h += "</p>";
    }
    s_wakeUploadOk = false;
    s_wakeUploadErr[0] = '\0';
    h += F("<p><a href='/wake'>← Назад</a></p></body></html>");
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
    String h = pageStart("Обновление прошивки");
    h += F("<h1>Обновление прошивки</h1>"
           "<p>Файл: <b>.pio/build/aegisdesk/firmware.bin</b> (после Build в PlatformIO). "
           "Запись ~30 с, потом часы перезагрузятся сами. Если таблица разделов менялась "
           "(сказано в инструкции этапа) — шить только через USB.</p>"
           "<form method='post' action='/update' enctype='multipart/form-data'>"
           "<input type='file' name='firmware' accept='.bin'>"
           "<button type='submit'>Обновить</button></form>"
           "<p><a href='/'>← Назад</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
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
    String h = pageStart("Обновление прошивки");
    if (s_otaOk) {
        h += F("<h1>Готово</h1><p>Перезагружаюсь. Через 20–30 с обнови главную страницу.</p>"
               "</body></html>");
        s_server.send(200, "text/html; charset=utf-8", h);
        Serial.println("Обновление: успешно, перезагрузка");
        delay(1500);  // дать странице уйти в браузер
        ESP.restart();
    }
    h += F("<h1>Не получилось</h1><p>Старая прошивка осталась. Причина: ");
    h += esc(Update.errorString());
    h += F("</p><p><a href='/update'>← Назад</a></p></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

// --- История и графики ------------------------------------------------------------
// Графики рисует браузер (SVG, без внешних библиотек и интернета) по данным
// /api/history. Часы только отдают числа.

static void handleHistoryPage() {
    String h = pageStart("История");
    h += F("<h1>История показаний</h1>"
           "<p><a href='#' onclick='load(24);return false'>Сутки</a> &nbsp; "
           "<a href='#' onclick='load(72);return false'>3 дня</a> &nbsp; "
           "<a href='#' onclick='load(168);return false'>Неделя</a></p>"
           "<div id='c'>Загружаю...</div><p><a href='/'>← Назад</a></p>"
           "<script>"
           "const M=[['co2','CO₂, ppm','#6cf',[800,1200]],['pm25','PM2.5, мкг/м³','#fc6',[15,35]],"
           "['temp','Температура, °C','#f88',[]],['rh','Влажность, %','#8cf',[]],"
           "['voc','VOC, индекс','#c9f',[150,250]],['rad','Радиация, мкР/ч','#9f9',[]]];"
           "function fmt(t){const d=new Date(t*1000);return d.toLocaleString('ru-RU',"
           "{day:'2-digit',month:'2-digit',hour:'2-digit',minute:'2-digit'})}"
           "function chart(d,k,name,col,lines){const v=d[k];if(!v||v.every(x=>x===null))return '';"
           "const W=600,H=160,P=34;let lo=Infinity,hi=-Infinity;"
           "v.forEach(x=>{if(x!==null){lo=Math.min(lo,x);hi=Math.max(hi,x)}});"
           "if(hi-lo<1){hi+=1;lo-=1}const X=i=>P+(W-P-4)*i/Math.max(1,v.length-1),"
           "Y=y=>H-16-(H-24)*(y-lo)/(hi-lo);let path='',pen=false;"
           "v.forEach((x,i)=>{if(x===null){pen=false;return}"
           "path+=(pen?'L':'M')+X(i).toFixed(1)+' '+Y(x).toFixed(1);pen=true});"
           "let g='';lines.forEach(l=>{if(l>lo&&l<hi)g+=`<line x1='${P}' x2='${W}' y1='${Y(l)}' y2='${Y(l)}' "
           "stroke='#555' stroke-dasharray='4'/>`});"
           "const last=[...v].reverse().find(x=>x!==null);"
           "return `<h2>${name}: ${last}</h2><svg viewBox='0 0 ${W} ${H}' style='width:100%'>"
           "<text x='0' y='12' fill='#aaa' font-size='11'>${hi}</text>"
           "<text x='0' y='${H-16}' fill='#aaa' font-size='11'>${lo}</text>"
           "<text x='${P}' y='${H-2}' fill='#aaa' font-size='11'>${fmt(d.t0)}</text>"
           "<text x='${W}' y='${H-2}' fill='#aaa' font-size='11' text-anchor='end'>"
           "${fmt(d.t0+(v.length-1)*d.step)}</text>${g}"
           "<path d='${path}' fill='none' stroke='${col}' stroke-width='1.5'/></svg>`}"
           "function load(h){fetch('/api/history?h='+h).then(r=>r.json()).then(d=>{"
           "document.getElementById('c').innerHTML=d.n?M.map(m=>chart(d,...m)).join(''):"
           "'<p>Истории пока нет: точка пишется раз в 5 минут, нужно точное время.</p>'})"
           ".catch(()=>document.getElementById('c').textContent='Не загрузилось')}"
           "load(24);</script></body></html>");
    s_server.send(200, "text/html; charset=utf-8", h);
}

static void handleHistoryApi() {
    uint32_t hours = s_server.hasArg("h") ? s_server.arg("h").toInt() : 24;
    if (hours < 1 || hours > 168) hours = 24;
    history_log::sendJson(s_server, hours);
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
    // Фразы голосового вопроса не отдаём: /api/state открыт без пароля.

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
    s_server.on("/radio", HTTP_POST, handleRadio);
    s_server.on("/wake", HTTP_GET, handleWakeGet);
    s_server.on("/history", HTTP_GET, handleHistoryPage);
    s_server.on("/api/history", HTTP_GET, handleHistoryApi);
    s_server.on("/update", HTTP_GET, handleUpdateGet);
    s_server.on("/update", HTTP_POST, handleUpdatePost, handleUpdateUpload);
    s_server.on("/wake", HTTP_POST, handleWakePost, handleWakeUpload);
    s_server.onNotFound(handleNotFound);
    // Заголовки для проверки «запрос со своей страницы» (sameOrigin).
    static const char* headerKeys[] = {"Origin", "Referer"};
    s_server.collectHeaders(headerKeys, 2);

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
