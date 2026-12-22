// telegram_task.cpp — описание модуля в telegram_task.h

#include "telegram_task.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <time.h>

#include "core/alerts.h"
#include "core/i18n.h"
#include "core/sensor_task.h"
#include "core/settings.h"
#include "core/state.h"
#include "services/alarm_radio.h"
#include "services/audio.h"
#include "services/camera.h"
#include "services/net_task.h"
#include "services/ota_github.h"
#include "services/reminders.h"
#include "services/report.h"
#include "alarm_clock.h"
#include "night.h"
#include "reminder.h"
#include "telegram_data.h"

namespace telegram_task {

static constexpr int POLL_TIMEOUT_S = 10;          // длинный опрос: сервер ждёт до 10 с
static constexpr uint32_t ERROR_PAUSE_MS = 15000;  // пауза после ошибки сети
static constexpr time_t MIN_VALID_TIME = 1735689600;

// Одно TLS-соединение на всё время работы: повторное подключение
// (рукопожатие TLS) — самая тяжёлая часть запроса.
static NetworkClientSecure s_client;
static HTTPClient s_http;

static int64_t s_lastUpdateId = 0;
static int s_lastReportYday = -1;

static bool alarm_clock_valid(const settings::Config& cfg) {
    return alarm_clock::parse(cfg.alarm.c_str(), cfg.alarmDays.c_str()).enabled;
}

// --- «Не беспокоить» ----------------------------------------------------------------
// /mute 8h глушит несрочные сообщения (CO₂, пыль, «включился», сводку) до
// времени s_muteUntil. Срок хранится в NVS: перезагрузка его не сбрасывает.
// Тихие часы (настройка quiet, «23-8») глушат несрочное каждую ночь.
// Радиация, питание, сбой приходят всегда.
static uint32_t s_muteUntil = 0;  // Unix-время, 0 — не заглушено
static volatile bool s_photoWanted = false;  // режим «нет дома»: снимок к тревоге

void requestPhoto() { s_photoWanted = true; }

static void saveMute() {
    Preferences p;
    if (p.begin("tg", false)) {
        p.putUInt("mute", s_muteUntil);
        p.end();
    }
}

static void loadMute() {
    Preferences p;
    if (p.begin("tg", true)) {
        s_muteUntil = p.getUInt("mute", 0);
        p.end();
    }
}

// true — несрочное сейчас не слать. «Нет дома» — шлём всё: хозяину важно
// знать о любой тревоге, а ночью он не спит рядом с часами.
static bool quietNow(const settings::Config& cfg) {
    if (cfg.away == "1") return false;
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME) return false;
    if (s_muteUntil != 0 && static_cast<uint32_t>(now) < s_muteUntil) return true;
    struct tm t;
    localtime_r(&now, &t);
    return night::isNight(night::parse(cfg.quiet.c_str()),
                          static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min));
}

using i18n::t;

// /alarm — показать, /alarm 7:00 — поставить, /alarm off — выключить,
// /alarm stop — заглушить звонящий.
static void alarmCommand(const char* arg, char* reply, size_t size) {
    if (strcmp(arg, "stop") == 0) {
        alarm_radio::stop();
        snprintf(reply, size, "%s", alarm_radio::ringing() ? t("⏰ Выключаю будильник", "⏰ Stopping the alarm")
                                                           : t("Будильник сейчас не звонит", "The alarm is not ringing"));
        return;
    }
    if (strcmp(arg, "off") == 0) {
        settings::set("alarm", "");
        snprintf(reply, size, "%s", t("⏰ Будильник выключен", "⏰ Alarm is off"));
        return;
    }
    if (*arg != '\0') {
        settings::set("alarm", arg);
    }
    const settings::Config cfg = settings::get();
    if (cfg.alarm.length() == 0) {
        snprintf(reply, size, "%s", t("⏰ Будильник выключен. Поставить: /alarm 7:00 (дни — настройка alarmdays)",
                                      "⏰ Alarm is off. Set: /alarm 7:00 (days — the alarmdays setting)"));
    } else {
        snprintf(reply, size, t("⏰ Будильник %s, дни %s, станция %s.%s Выключить: /alarm off",
                                "⏰ Alarm %s, days %s, station %s.%s Turn off: /alarm off"),
                 cfg.alarm.c_str(),
                 cfg.alarmDays.length() ? cfg.alarmDays.c_str() : t("каждый день", "every day"),
                 cfg.alarmStation.length() ? cfg.alarmStation.c_str() : "1",
                 *arg != '\0' && !alarm_clock_valid(cfg)
                     ? t(" ⚠️ Время не понял, нужно вида 7:00.", " ⚠️ Could not read the time, use 7:00.")
                     : "");
    }
}

// Список, который человек видел последним: по нему понимаем «/remind del 2».
static reminders::Item s_shown[reminders::MAX];
static int s_shownCount = 0;

// /remind — список, /remind 18:30 текст, /remind 30m текст, /remind del 2.
static void remindCommand(const char* arg, char* reply, size_t size) {
    const char* head = "";
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME) {
        snprintf(reply, size, "%s", i18n::t("Время ещё не известно, напоминания пока не работают",
                                            "The time is not known yet, reminders do not work"));
        return;
    }
    if (strncmp(arg, "del ", 4) == 0) {
        // Номер — из последнего списка, который видел человек, а не из
        // текущего: пока он отвечал, одно могло сработать.
        const int n = atoi(arg + 4);
        if (n < 1 || n > s_shownCount) {
            head = i18n::t("Такого номера в последнем списке нет. Вот список:\n",
                           "No such number in the last list. Here is the list:\n");
        } else if (reminders::remove(s_shown[n - 1])) {
            head = i18n::t("🗑 Удалено.\n", "🗑 Deleted.\n");
        } else {
            head = i18n::t("Это напоминание уже сработало или удалено.\n",
                           "That reminder has already fired or been deleted.\n");
        }
    } else if (*arg != '\0') {
        struct tm lt;
        localtime_r(&now, &lt);
        const char* text = "";
        const int64_t when = reminder::parse(arg, now, lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec, &text);
        if (when == 0) {
            snprintf(reply, size, "%s", i18n::t("Не понял время. Примеры: /remind 18:30 духовка, /remind 30m чай",
                                                "Could not read the time. Examples: /remind 18:30 oven, /remind 30m tea"));
            return;
        }
        if (!reminders::add(static_cast<uint32_t>(when), text)) {
            snprintf(reply, size, "%s", i18n::t("Не добавил: уже 8 напоминаний. Удалить: /remind del 1",
                                                "Not added: 8 reminders already. Delete: /remind del 1"));
            return;
        }
    }
    reminders::Item* items = s_shown;
    const int n = s_shownCount = reminders::list(items, reminders::MAX);
    size_t used = snprintf(reply, size, "%s%s", head, n == 0 ? i18n::t("🔔 Напоминаний нет. Поставить: /remind 18:30 текст",
                                                             "🔔 No reminders. Add: /remind 18:30 text")
                                                     : i18n::t("🔔 Напоминания:\n", "🔔 Reminders:\n"));
    for (int i = 0; i < n && used < size; ++i) {
        const time_t w = items[i].when;
        struct tm lt;
        localtime_r(&w, &lt);
        used += snprintf(reply + used, size - used, "%d. %02d.%02d %02d:%02d — %s\n", i + 1, lt.tm_mday,
                         lt.tm_mon + 1, lt.tm_hour, lt.tm_min, items[i].text);
    }
    if (n > 0 && used < size) {
        snprintf(reply + used, size - used, "%s", i18n::t("Удалить: /remind del 1", "Delete: /remind del 1"));
    }
}

static void muteCommand(const char* arg, char* reply, size_t size) {
    const time_t now = time(nullptr);
    if (*arg == '\0') {
        if (s_muteUntil != 0 && now >= MIN_VALID_TIME && static_cast<uint32_t>(now) < s_muteUntil) {
            snprintf(reply, size, t("🔕 Тихо ещё %lu мин. Включить: /mute off",
                                    "🔕 Muted for %lu more min. Unmute: /mute off"),
                     (unsigned long)((s_muteUntil - now) / 60));
        } else {
            snprintf(reply, size, "%s", t("Не беспокоить: /mute 8h, /mute 30m, /mute off. "
                                          "Радиация и питание приходят всегда.",
                                          "Do not disturb: /mute 8h, /mute 30m, /mute off. "
                                          "Radiation and power alerts always come."));
        }
        return;
    }
    const int32_t sec = telegram_data::parseDuration(arg);
    if (sec < 0) {
        snprintf(reply, size, "%s", t("Не понял срок. Примеры: /mute 8h, /mute 30m, /mute 2d, /mute off",
                                      "Could not read the duration. Examples: /mute 8h, /mute 30m, /mute 2d, /mute off"));
        return;
    }
    if (sec > 0 && now < MIN_VALID_TIME) {
        snprintf(reply, size, "%s", t("Время ещё не известно, /mute пока не работает",
                                      "The time is not known yet, /mute does not work"));
        return;
    }
    s_muteUntil = sec == 0 ? 0 : static_cast<uint32_t>(now) + sec;
    saveMute();
    if (sec == 0) {
        snprintf(reply, size, "%s", t("🔔 Сообщения снова приходят", "🔔 Messages are back on"));
    } else {
        struct tm t;
        const time_t until = s_muteUntil;
        localtime_r(&until, &t);
        snprintf(reply, size, i18n::t("🔕 Тихо до %02d:%02d %02d.%02d. Радиация и питание — всё равно сразу.",
                                "🔕 Muted until %02d:%02d %02d.%02d. Radiation and power alerts still come at once."),
                 t.tm_hour, t.tm_min, t.tm_mday, t.tm_mon + 1);
    }
}

static String apiUrl(const String& token, const char* method) {
    return String("https://api.telegram.org/bot") + token + "/" + method;
}

// Telegram попросил подождать (429): до этого момента ничего не шлём.
static uint32_t s_holdStartMs = 0;
static uint32_t s_holdMs = 0;
static bool onHold() { return s_holdMs != 0 && millis() - s_holdStartMs < s_holdMs; }

static void setTokenBad(bool bad) {
    state::modify([&](state::Snapshot& s) { s.tgTokenBad = bad; });
}

// POST sendMessage. false — не ушло, но позже может уйти: повторить.
// true — Telegram принял или сообщение снято: повтор не поможет, а оно
// держало бы за собой все следующие тревоги (разбор 19.12).
static bool sendText(const String& token, int64_t chatId, const char* text) {
    static char body[1400];
    if (telegram_data::buildSendMessage(chatId, text, body, sizeof(body)) == 0) {
        Serial.println("Telegram: сообщение слишком длинное");
        state::modify([](state::Snapshot& s) { ++s.tgDropped; });
        return true;  // повторять бессмысленно
    }
    if (!s_http.begin(s_client, apiUrl(token, "sendMessage"))) {
        return false;
    }
    s_http.addHeader("Content-Type", "application/json");
    const int code = s_http.POST(reinterpret_cast<uint8_t*>(body), strlen(body));
    const String answer = code > 0 && code != HTTP_CODE_OK ? s_http.getString() : String();
    s_http.end();
    using telegram_data::SendVerdict;
    const SendVerdict verdict = telegram_data::sendVerdict(code);
    if (verdict == SendVerdict::Ok) return true;
    // 401 и 404 — неверный токен, 400 «chat not found» — неверный chat или
    // ты ещё не нажал «Start» в боте, 403 — бот заблокирован.
    Serial.printf("Telegram: sendMessage HTTP %d %s\n", code, answer.substring(0, 120).c_str());
    if (code == 429) {
        const uint32_t sec = telegram_data::parseRetryAfter(answer.c_str(), answer.length());
        s_holdStartMs = millis();
        s_holdMs = (sec > 0 ? sec : 30) * 1000UL;
        Serial.printf("Telegram: слишком часто, жду %lu с\n", (unsigned long)(s_holdMs / 1000));
    }
    if (verdict == SendVerdict::BadToken) setTokenBad(true);
    if (verdict == SendVerdict::Drop) {
        state::modify([](state::Snapshot& s) { ++s.tgDropped; });
        Serial.println("Telegram: сообщение не принято, повторять не буду");
        return true;
    }
    return false;
}

// /photo: снимок с камеры. Тело запроса собирается целиком в PSRAM
// (кадр 30-80 КБ), камера освобождается до отправки.
// Возвращает пустую строку, если фото ушло, иначе текст ответа.
static const char* sendPhoto(const String& token, int64_t chatId) {
    camera::Status st;
    camera_fb_t* fb = camera::acquire(st);
    if (fb == nullptr) {
        return camera::statusText(st);
    }
    char head[512];
    char caption[48];
    struct tm t;
    if (time(nullptr) > MIN_VALID_TIME && getLocalTime(&t, 0)) {
        strftime(caption, sizeof(caption), "AegisDesk, %d.%m %H:%M", &t);
    } else {
        snprintf(caption, sizeof(caption), "AegisDesk");
    }
    const size_t headLen = telegram_data::buildPhotoHead(chatId, caption, head, sizeof(head));
    const char* tail = telegram_data::photoTail();
    const size_t tailLen = strlen(tail);
    const size_t total = headLen + fb->len + tailLen;
    uint8_t* body = static_cast<uint8_t*>(heap_caps_malloc(total, MALLOC_CAP_SPIRAM));
    if (body == nullptr || headLen == 0) {
        camera::release(fb);
        heap_caps_free(body);
        return i18n::t("Не хватило памяти под снимок", "Not enough memory for the photo");
    }
    memcpy(body, head, headLen);
    memcpy(body + headLen, fb->buf, fb->len);
    memcpy(body + headLen + fb->len, tail, tailLen);
    camera::release(fb);

    const char* result = i18n::t("Снимок не отправился, попробуй ещё раз", "The photo was not sent, try again");
    if (s_http.begin(s_client, apiUrl(token, "sendPhoto"))) {
        s_http.addHeader("Content-Type", "multipart/form-data; boundary=" TELEGRAM_PHOTO_BOUNDARY);
        const int code = s_http.POST(body, total);
        if (code == HTTP_CODE_OK) {
            result = "";
        } else {
            Serial.printf("Telegram: sendPhoto HTTP %d %s\n", code,
                          code > 0 ? s_http.getString().substring(0, 120).c_str() : "");
        }
        s_http.end();
    }
    heap_caps_free(body);
    return result;
}

// Текст после команды: «/radio 2» -> «2». Пустая строка, если аргумента нет.
static const char* argOf(const char* text) {
    const char* sp = strchr(text, ' ');
    if (sp == nullptr) {
        return "";
    }
    while (*sp == ' ') {
        ++sp;
    }
    return sp;
}

// /radio: без аргумента — список станций; номер, next, off.
static void radioCommand(const char* arg, char* reply, size_t size) {
    const state::Snapshot s = state::get();
    if (strcmp(arg, "off") == 0 || strcmp(arg, "stop") == 0) {
        audio::radioStop();
        snprintf(reply, size, "%s", t("Радио выключаю", "Stopping the radio"));
        return;
    }
    if (strcmp(arg, "next") == 0) {
        audio::radioNext(1);
        snprintf(reply, size, "%s", t("Следующая станция", "Next station"));
        return;
    }
    const int n = atoi(arg);
    if (n >= 1 && n <= audio::stationCount()) {
        char name[32];
        audio::stationName(n - 1, name, sizeof(name));
        audio::radioPlay(n - 1);
        snprintf(reply, size, t("Включаю %d. %s", "Playing %d. %s"), n, name);
        return;
    }
    reply[0] = '\0';
    size_t used = 0;
    used += snprintf(reply + used, size - used, "%s\n",
                     s.radioIndex >= 0 ? t("📻 Сейчас играет:", "📻 Now playing:")
                                       : t("📻 Радио выключено. Станции:", "📻 Radio is off. Stations:"));
    if (s.radioIndex >= 0) {
        used += snprintf(reply + used, size - used, "%s%s%s\n\n%s\n", s.radioName,
                         s.streamTitle[0] ? " — " : "", s.streamTitle, t("Станции:", "Stations:"));
    }
    for (int i = 0; i < audio::stationCount() && used < size; ++i) {
        char name[32];
        audio::stationName(i, name, sizeof(name));
        used += snprintf(reply + used, size - used, "/radio %d — %s\n", i + 1, name);
    }
    if (used < size) {
        snprintf(reply + used, size - used, "%s", t("/radio next, /radio off, громкость: /vol 12",
                                                    "/radio next, /radio off, volume: /vol 12"));
    }
}

static void handleCommand(const String& token, int64_t chatId, const char* text) {
    char cmd[16];
    telegram_data::commandOf(text, cmd, sizeof(cmd));
    static char reply[1200];
    const state::Snapshot s = state::get();

    if (strcmp(cmd, "status") == 0) {
        report::full(s, reply, sizeof(reply));
    } else if (strcmp(cmd, "air") == 0) {
        report::air(s, reply, sizeof(reply));
    } else if (strcmp(cmd, "rad") == 0) {
        report::radiation(s, reply, sizeof(reply));
    } else if (strcmp(cmd, "weather") == 0) {
        report::weather(s, reply, sizeof(reply));
    } else if (strcmp(cmd, "fwupdate") == 0) {
        // /fwupdate — проверить релиз на GitHub, /fwupdate install — установить.
        if (strcmp(argOf(text), "install") == 0) {
            if (!ota_github::updateAvailable()) {
                snprintf(reply, sizeof(reply), "%s", t("Сначала /fwupdate — проверить, есть ли новая версия",
                                                       "First /fwupdate to check for a new version"));
            } else if (ota_github::install()) {
                snprintf(reply, sizeof(reply), "%s", t("Скачиваю и устанавливаю, около минуты. Сообщу перед перезагрузкой",
                                                       "Downloading and installing, about a minute. I'll report before restarting"));
            } else {
                snprintf(reply, sizeof(reply), "%s", t("Уже идёт обновление или нет Wi-Fi", "Update already running or no Wi-Fi"));
            }
        } else {
            snprintf(reply, sizeof(reply), t("Версия %s. %s", "Version %s. %s"), AEGIS_VERSION,
                     ota_github::check(true) ? t("Проверяю GitHub, ответ придёт следом", "Checking GitHub, the answer follows")
                                             : t("Проверка уже идёт", "A check is already running"));
        }
    } else if (strcmp(cmd, "away") == 0) {
        // /away on — «нет дома», /away off — дома, /away — что сейчас.
        const char* a = argOf(text);
        if (strcmp(a, "on") == 0 || strcmp(a, "off") == 0) {
            settings::set("away", strcmp(a, "on") == 0 ? "1" : "");
        }
        snprintf(reply, sizeof(reply), "%s",
                 settings::get().away == "1"
                     ? t("🚪 Режим «нет дома»: все тревоги сразу, со снимком (если камера разрешена), "
                         "и сообщу, если CO₂ вырастет — значит, кто-то пришёл. Выключить: /away off",
                         "🚪 Away mode: all alerts at once, with a photo (if the camera is allowed), and "
                         "I'll tell you if CO₂ rises — someone came in. Turn off: /away off")
                     : t("🏠 Режим «дома». Включить «нет дома»: /away on", "🏠 Home mode. Turn on away: /away on"));
    } else if (strcmp(cmd, "week") == 0) {
        report::weekly(reply, sizeof(reply));
        if (reply[0] == '\0') {
            snprintf(reply, sizeof(reply), "%s", t("📅 Архив по дням пока пуст: первая запись — после полуночи",
                                                   "📅 The daily archive is empty: the first record comes after midnight"));
        }
    } else if (strcmp(cmd, "stats") == 0) {
        // /stats — за сутки, /stats 168 — за неделю (часы, 1..168).
        int hours = atoi(argOf(text));
        if (hours < 1 || hours > 168) hours = 24;
        report::stats(static_cast<uint32_t>(hours), reply, sizeof(reply));
    } else if (strcmp(cmd, "markets") == 0) {
        report::markets(s, reply, sizeof(reply));
    } else if (strcmp(cmd, "refresh") == 0) {
        net_task::requestRefresh();
        snprintf(reply, sizeof(reply), "%s", t("Обновляю погоду и рынки, через минуту /status",
                                               "Updating weather and markets, /status in a minute"));
    } else if (strcmp(cmd, "radio") == 0) {
        radioCommand(argOf(text), reply, sizeof(reply));
    } else if (strcmp(cmd, "vol") == 0) {
        const char* arg = argOf(text);
        if (*arg == '\0') {
            snprintf(reply, sizeof(reply), t("Громкость %d из 21. Изменить: /vol 12",
                                             "Volume %d of 21. Change: /vol 12"), s.volume);
        } else {
            const int v = constrain(atoi(arg), 0, 21);
            audio::setVolume(v);
            snprintf(reply, sizeof(reply), t("Громкость %d", "Volume %d"), v);
        }
    } else if (strcmp(cmd, "photo") == 0) {
        const char* err = sendPhoto(token, chatId);
        if (*err == '\0') {
            return;  // фото и есть ответ
        }
        snprintf(reply, sizeof(reply), "%s", err);
    } else if (strcmp(cmd, "alarm") == 0) {
        alarmCommand(argOf(text), reply, sizeof(reply));
    } else if (strcmp(cmd, "remind") == 0) {
        remindCommand(argOf(text), reply, sizeof(reply));
    } else if (strcmp(cmd, "mute") == 0) {
        muteCommand(argOf(text), reply, sizeof(reply));
    } else if (strcmp(cmd, "calibrate") == 0) {
        // Только по явному «/calibrate 420»: случайная калибровка в комнате
        // сдвинула бы все показания CO₂.
        const int ppm = atoi(argOf(text));
        if (ppm < 380 || ppm > 2000) {
            snprintf(reply, sizeof(reply), "%s",
                     t("Калибровка CO₂: вынести часы на улицу или к открытому окну на 5 минут, "
                       "затем /calibrate 420. Ответ придёт через пару секунд.",
                       "CO₂ calibration: put the clock outside or by an open window for 5 minutes, "
                       "then /calibrate 420. The answer comes in a few seconds."));
        } else {
            sensor_task::requestCo2Calibration(static_cast<uint16_t>(ppm));
            snprintf(reply, sizeof(reply), t("Калибрую CO₂ на %d ppm...", "Calibrating CO₂ to %d ppm..."), ppm);
        }
    } else if (strcmp(cmd, "lang") == 0) {
        const char* arg = argOf(text);
        if (strcmp(arg, "ru") == 0 || strcmp(arg, "en") == 0) settings::set("lang", arg);
        snprintf(reply, sizeof(reply), "%s", t("Язык: русский. English: /lang en",
                                               "Language: English. Русский: /lang ru"));
    } else if (strcmp(cmd, "test") == 0) {
        alerts::post("%s", t("🧪 Проверка тревог: если ты это читаешь, тревоги доходят",
                             "🧪 Alert test: if you read this, alerts get through"));
        snprintf(reply, sizeof(reply), "%s", t("Проверочная тревога поставлена в очередь", "Test alert queued"));
    } else {
        // /start, /help и всё непонятное — список команд.
        snprintf(reply, sizeof(reply), "%s", i18n::en() ?
                 "AegisDesk here. Commands:\n"
                 "/status — full summary\n"
                 "/air — room air\n"
                 "/rad — radiation\n"
                 "/weather — weather\n"
                 "/markets — crypto and exchange rates\n"
                 "/refresh — update internet data\n"
                 "/radio — radio: list, /radio 2, /radio next, /radio off\n"
                 "/vol — volume 0..21, e.g. /vol 12\n"
                 "/photo — camera snapshot (if the camera is allowed)\n"
                 "/alarm — radio alarm: /alarm 7:00, /alarm off, /alarm stop\n"
                 "/remind — reminder: /remind 18:30 oven, /remind 30m tea\n"
                 "/stats — min / avg / max for a day, /stats 168 — for a week\n"
                 "/week — this week vs last week (also every Monday in the report)\n"
                 "/fwupdate — check for new firmware, /fwupdate install — install it\n"
                 "/away on|off — away mode: all alerts, photo, \"someone came in\"\n"
                 "/mute — do not disturb: /mute 8h, /mute off\n"
                 "/calibrate — CO₂ calibration in fresh air\n"
                 "/lang — language: /lang ru, /lang en\n"
                 "/test — test alert\n\n"
                 "Alerts (CO₂, dust, radiation, power) come by themselves." :
                 "AegisDesk на связи. Команды:\n"
                 "/status — полная сводка\n"
                 "/air — воздух в комнате\n"
                 "/rad — радиация\n"
                 "/weather — погода\n"
                 "/markets — крипта и курсы\n"
                 "/refresh — обновить данные из интернета\n"
                 "/radio — радио: список, /radio 2, /radio next, /radio off\n"
                 "/vol — громкость 0..21, например /vol 12\n"
                 "/photo — снимок с камеры (если камера разрешена)\n"
                 "/alarm — будильник с радио: /alarm 7:00, /alarm off, /alarm stop\n"
                 "/remind — напоминание: /remind 18:30 духовка, /remind 30m чай\n"
                 "/stats — мин / сред / макс за сутки, /stats 168 — за неделю\n"
                 "/week — эта неделя против прошлой (и по понедельникам в сводке)\n"
                 "/fwupdate — проверить новую прошивку, /fwupdate install — установить\n"
                 "/away on|off — «нет дома»: все тревоги, снимок, «кто-то пришёл»\n"
                 "/mute — не беспокоить: /mute 8h, /mute off\n"
                 "/calibrate — калибровка CO₂ на свежем воздухе\n"
                 "/lang — язык: /lang ru, /lang en\n"
                 "/test — проверочная тревога\n\n"
                 "Тревоги (CO₂, пыль, радиация, питание) приходят сами.");
    }
    sendText(token, chatId, reply);
}

// Один длинный опрос. false — ошибка сети или токена.
static bool pollUpdates(const String& token, int64_t allowedChat) {
    // offset = последний обработанный + 1: Telegram удалит старые обновления.
    const String url = apiUrl(token, "getUpdates") + "?timeout=" + POLL_TIMEOUT_S +
                       "&offset=" + String((long long)(s_lastUpdateId + 1)) +
                       "&limit=" + String(telegram_data::MAX_MESSAGES) +  // не больше, чем разберём
                       "&allowed_updates=%5B%22message%22%5D";  // ["message"]
    if (!s_http.begin(s_client, url)) {
        return false;
    }
    const int code = s_http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("Telegram: getUpdates HTTP %d%s\n", code,
                      code == 401 || code == 404 ? " (неверный токен: set tg ...)" : "");
        if (code == 401 || code == 404) setTokenBad(true);
        s_http.end();
        return false;
    }
    const String body = s_http.getString();
    s_http.end();
    setTokenBad(false);  // токен принят

    static telegram_data::Message msgs[telegram_data::MAX_MESSAGES];
    const int n = telegram_data::parseUpdates(body.c_str(), body.length(), msgs, s_lastUpdateId);
    for (int i = 0; i < n; ++i) {
        const telegram_data::Message& m = msgs[i];
        if (allowedChat == 0 || m.chatId != allowedChat) {
            // Чужой чат: молчим. В лог — чтобы при настройке узнать свой id.
            Serial.printf("Telegram: сообщение от чата %lld (%s) — не мой чат. "
                          "Если это ты: set chat %lld\n",
                          (long long)m.chatId, m.fromName, (long long)m.chatId);
            continue;
        }
        handleCommand(token, m.chatId, m.text);
    }
    return n >= 0;
}

// Ежедневная сводка в час, заданный настройкой report.
static void maybeDailyReport(const settings::Config& cfg, int64_t chat) {
    if (cfg.report.length() == 0 || cfg.report.length() > 2) {
        return;
    }
    // Только цифры: toInt() даёт 0 для «off», и сводка шла бы в полночь.
    for (size_t i = 0; i < cfg.report.length(); ++i) {
        if (!isdigit(static_cast<unsigned char>(cfg.report[i]))) return;
    }
    const int hour = cfg.report.toInt();
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME || hour < 0 || hour > 23) {
        return;
    }
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_hour != hour || t.tm_yday == s_lastReportYday) {
        return;
    }
    if (s_muteUntil != 0 && static_cast<uint32_t>(now) < s_muteUntil) {
        s_lastReportYday = t.tm_yday;  // заглушено: сегодня сводку пропускаем
        return;
    }
    static char text[1200];
    report::full(state::get(), text, sizeof(text));
    // По понедельникам — ещё итог недели против прошлой.
    if (t.tm_wday == 1) {
        char week[400];
        report::weekly(week, sizeof(week));
        if (week[0] != '\0') {
            const size_t len = strlen(text);
            snprintf(text + len, sizeof(text) - len, "\n%s", week);
        }
    }
    if (sendText(cfg.tgToken, chat, text)) {
        s_lastReportYday = t.tm_yday;
    }
}

static void taskBody(void*) {
    s_client.useBuiltinCACertBundle();
    s_http.setReuse(true);  // держать соединение между запросами
    s_http.setTimeout((POLL_TIMEOUT_S + 10) * 1000);
    s_http.setConnectTimeout(10000);

    static char pending[alerts::MAX_TEXT];
    bool hasPending = false;
    bool pendingUrgent = true;
    bool announced = false;
    loadMute();

    for (;;) {
        const settings::Config cfg = settings::get();
        const int64_t chat = cfg.tgChat.length() > 0 ? atoll(cfg.tgChat.c_str()) : 0;

        if (cfg.tgToken.length() == 0) setTokenBad(false);  // бота выключили — предупреждать не о чем
        if (cfg.tgToken.length() == 0 || WiFi.status() != WL_CONNECTED) {
            vTaskDelay(pdMS_TO_TICKS(2000));
            continue;
        }
        if (!announced) {
            announced = true;
            Serial.println(chat == 0
                ? "Telegram: токен задан, чат нет. Напиши боту что-нибудь — id чата появится в логе"
                : "Telegram: бот запущен");
        }

        // 1. Тревоги из очереди. Не отправилось — пробуем то же сообщение позже.
        if (chat != 0 && !onHold()) {
            while (hasPending || alerts::take(pending, sizeof(pending), 0, pendingUrgent)) {
                if (!pendingUrgent && quietNow(cfg)) {
                    Serial.println("Telegram: тихий режим, несрочное не отправлено");
                    hasPending = false;
                    continue;
                }
                hasPending = true;
                if (!sendText(cfg.tgToken, chat, pending)) {
                    break;
                }
                hasPending = false;
            }
            // Снимок к тревоге «нет дома» — после текста, чтобы было понятно, о чём он.
            if (s_photoWanted && !hasPending) {
                s_photoWanted = false;
                const char* err = sendPhoto(cfg.tgToken, chat);
                if (*err != '\0') Serial.printf("Telegram: снимок к тревоге не ушёл: %s\n", err);
            }
            maybeDailyReport(cfg, chat);
        }

        // 2. Входящие команды (ждём до 10 с).
        if (!pollUpdates(cfg.tgToken, chat) || hasPending) {
            vTaskDelay(pdMS_TO_TICKS(ERROR_PAUSE_MS));
        }
    }
}

void start() {
    // Ядро 0, приоритет 1 (самый низкий из наших): бот подождёт.
    xTaskCreatePinnedToCore(taskBody, "telegram", 12288, nullptr, 1, nullptr, 0);
}

}  // namespace telegram_task
