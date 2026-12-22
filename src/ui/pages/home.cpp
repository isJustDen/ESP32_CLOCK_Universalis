// =============================================================================
//  Главная: большие часы, дата, воздух и погода карточками
// =============================================================================
//  Слева — время и дата, справа — две карточки: воздух (цвет уровня, CO₂)
//  и погода. Под датой две кнопки: «Спросить» (голосовой вопрос) и радио
//  вкл/выкл, 🔔 — напоминания. Всё касанием, энкодер не нужен. Внизу строка событий: радио, голосовой вопрос, режим первой
//  настройки Wi‑Fi (имя сети и пароль платы).
// =============================================================================

#include <Arduino.h>
#include <math.h>
#include <time.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "services/audio.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr time_t MIN_VALID_TIME = 1735689600;

static struct {
    lv_obj_t* clock;
    lv_obj_t* seconds;
    lv_obj_t* date;
    lv_obj_t* airDot;
    lv_obj_t* airLevel;
    lv_obj_t* airCo2;
    lv_obj_t* weatherTemp;
    lv_obj_t* weatherDesc;
    lv_obj_t* status;
    lv_obj_t* radioBtn;
    lv_obj_t* away;      // «Нет дома» включён: видно сразу, касание — выключить
} H;

static void refreshHome() {
    const state::Snapshot s = state::get();
    const time_t now = time(nullptr);
    if (now >= MIN_VALID_TIME) {
        struct tm tm;
        localtime_r(&now, &tm);
        lv_label_set_text_fmt(H.clock, "%02d:%02d", tm.tm_hour, tm.tm_min);
        lv_label_set_text_fmt(H.seconds, "%02d", tm.tm_sec);
        if (i18n::en()) {  // «Monday, December 14»
            lv_label_set_text_fmt(H.date, "%s, %s %d", i18n::weekday(tm.tm_wday),
                                  i18n::monthGenitive(tm.tm_mon), tm.tm_mday);
        } else {           // «понедельник, 14 декабря»
            lv_label_set_text_fmt(H.date, "%s, %d %s", i18n::weekday(tm.tm_wday), tm.tm_mday,
                                  i18n::monthGenitive(tm.tm_mon));
        }
    } else {
        lv_label_set_text(H.clock, "--:--");
        lv_label_set_text(H.seconds, "");
        lv_label_set_text(H.date, t("Время не выставлено: Настройки → Время",
                                    "Time not set: Settings → Time"));
    }

    const air_quality::Level lvl = s.airResult.overall;
    lv_obj_set_style_bg_color(H.airDot, theme::levelColor(lvl), 0);
    lv_label_set_text(H.airLevel, i18n::en() ? air_quality::levelNameEn(lvl) : air_quality::levelName(lvl));
    if (isnan(s.air.co2Ppm)) {
        lv_label_set_text(H.airCo2, "CO₂ —");
    } else {
        lv_label_set_text_fmt(H.airCo2, "CO₂ %.0f ppm", s.air.co2Ppm);
    }

    if (s.weather.valid) {
        lv_label_set_text_fmt(H.weatherTemp, "%+.0f°", s.weather.tempC);
        lv_label_set_text(H.weatherDesc, s.weather.description);
    } else {
        lv_label_set_text(H.weatherTemp, "—");
        lv_label_set_text(H.weatherDesc, t("нет данных", "no data"));
    }

    // «Нет дома»: напоминание под датой, чтобы не забыть выключить, вернувшись.
    lv_obj_set_hidden(H.away, !s.away);

    // Строка событий: самое важное сейчас.
    if (s.apActive) {
        lv_label_set_text_fmt(H.status, t("Настройка: сеть %s, пароль %s, http://192.168.4.1",
                                          "Setup: Wi‑Fi %s, password %s, http://192.168.4.1"),
                              s.apSsid, s.apPass);
    } else if (s.radAlarm) {
        lv_label_set_text_fmt(H.status, t(LV_SYMBOL_WARNING " РАДИАЦИЯ %.1f мкР/ч", LV_SYMBOL_WARNING " RADIATION %.1f µR/h"), s.radDynamic);
    } else if (!s.radTubeOk) {
        lv_label_set_text(H.status, !s.hasRadsens
                                        ? t(LV_SYMBOL_WARNING " RadSens пропал: радиация не контролируется",
                                            LV_SYMBOL_WARNING " RadSens is gone: radiation is not monitored")
                                        : t(LV_SYMBOL_WARNING " Счётчик Гейгера молчит 15 мин: проверь RadSens",
                                            LV_SYMBOL_WARNING " Geiger counter silent for 15 min: check the RadSens"));
    } else if (s.tgTokenBad) {
        lv_label_set_text(H.status, t(LV_SYMBOL_WARNING " Telegram: неверный токен, тревоги не уходят",
                                      LV_SYMBOL_WARNING " Telegram: wrong token, alerts are not sent"));
    } else if (s.closeWindowHint) {
        lv_label_set_text(H.status, t(LV_SYMBOL_OK "  Можно закрывать окно", LV_SYMBOL_OK "  You can close the window"));
    } else if (s.sound == state::SoundMode::Listening || s.sound == state::SoundMode::Thinking ||
               s.sound == state::SoundMode::Speaking) {
        lv_label_set_text(H.status, s.voiceReply[0] ? s.voiceReply : t("Слушаю...", "Listening..."));
    } else if (s.radioIndex >= 0) {
        lv_label_set_text_fmt(H.status, LV_SYMBOL_AUDIO " %s%s%s", s.radioName, s.streamTitle[0] ? " — " : "",
                              s.streamTitle);
    } else {
        lv_label_set_text(H.status, i18n::en() ? air_quality::adviceEn(s.airResult) : s.airResult.advice);
    }
    lv_obj_set_style_text_color(H.status, s.radAlarm ? theme::bad() : (!s.radTubeOk || s.tgTokenBad) ? theme::warn() : theme::muted(), 0);
    lv_label_set_text(lv_obj_get_child(H.radioBtn, 0),
                      s.radioIndex >= 0 ? LV_SYMBOL_STOP "  " LV_SYMBOL_AUDIO : LV_SYMBOL_PLAY "  " LV_SYMBOL_AUDIO);
}

// Вернулся домой: касание надписи выключает «Нет дома».
static void awayOffCb(lv_event_t*) {
    settings::set("away", "");
    app::toast(t("Режим «нет дома» выключен", "Away mode is off"));
}

// Голосовой вопрос: как долгое нажатие энкодера или «Hey Jarvis».
static void askCb(lv_event_t*) { audio::listen(); }
static void remindersCb(lv_event_t*) { openReminders(); }

// Радио: играет — выключить, молчит — последняя станция.
static void radioCb(lv_event_t*) {
    if (state::get().radioIndex >= 0) audio::radioStop();
    else audio::radioPlay(-1);
}

void buildHome(lv_obj_t* tile) {
    H.clock = theme::label(tile, fonts::huge(), theme::text(), "--:--");
    lv_obj_align(H.clock, LV_ALIGN_TOP_LEFT, 16, 30);
    H.seconds = theme::label(tile, fonts::large(), theme::accent(), "");
    lv_obj_align_to(H.seconds, H.clock, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -10);
    H.date = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_set_width(H.date, 270);
    lv_label_set_long_mode(H.date, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(H.date, LV_ALIGN_TOP_LEFT, 20, 120);
    H.away = theme::label(tile, fonts::small(), theme::warn(),
                          t(LV_SYMBOL_HOME "  Нет дома (коснись — выключить)", LV_SYMBOL_HOME "  Away (tap to turn off)"));
    lv_obj_align(H.away, LV_ALIGN_TOP_LEFT, 20, 142);
    lv_obj_set_clickable(H.away, true);
    lv_obj_set_ext_click_area(H.away, 10);
    lv_obj_add_event_cb(H.away, awayOffCb, LV_EVENT_CLICKED, nullptr);
    lv_obj_set_hidden(H.away, true);

    // Карточка воздуха.
    lv_obj_t* air = theme::cardBox(tile, 170, 100);
    lv_obj_align(air, LV_ALIGN_TOP_RIGHT, -12, 14);
    lv_obj_t* airTitle = theme::label(air, fonts::small(), theme::muted(), t("Воздух", "Air"));
    lv_obj_align(airTitle, LV_ALIGN_TOP_LEFT, 0, 0);
    H.airDot = theme::box(air, 14, 14);
    lv_obj_set_style_radius(H.airDot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(H.airDot, LV_OPA_COVER, 0);
    lv_obj_align(H.airDot, LV_ALIGN_LEFT_MID, 0, 2);
    H.airLevel = theme::label(air, fonts::normal(), theme::text(), "");
    lv_obj_align(H.airLevel, LV_ALIGN_LEFT_MID, 22, 2);
    H.airCo2 = theme::label(air, fonts::small(), theme::muted(), "");
    lv_obj_align(H.airCo2, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    // Карточка погоды.
    lv_obj_t* w = theme::cardBox(tile, 170, 100);
    lv_obj_align(w, LV_ALIGN_TOP_RIGHT, -12, 124);
    lv_obj_t* wTitle = theme::label(w, fonts::small(), theme::muted(), t("Погода", "Weather"));
    lv_obj_align(wTitle, LV_ALIGN_TOP_LEFT, 0, 0);
    H.weatherTemp = theme::label(w, fonts::large(), theme::text(), "—");
    lv_obj_align(H.weatherTemp, LV_ALIGN_LEFT_MID, 0, 4);
    H.weatherDesc = theme::label(w, fonts::small(), theme::muted(), "");
    lv_obj_set_width(H.weatherDesc, 150);
    lv_label_set_long_mode(H.weatherDesc, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(H.weatherDesc, LV_ALIGN_BOTTOM_LEFT, 0, 0);

    lv_obj_t* ask = theme::button(tile, i18n::t(LV_SYMBOL_VOLUME_MAX "  Спросить", LV_SYMBOL_VOLUME_MAX "  Ask"), askCb);
    lv_obj_align(ask, LV_ALIGN_TOP_LEFT, 16, 168);
    H.radioBtn = theme::button(tile, LV_SYMBOL_PLAY "  " LV_SYMBOL_AUDIO, radioCb, nullptr, false);
    lv_obj_align_to(H.radioBtn, ask, LV_ALIGN_OUT_RIGHT_MID, 10, 0);
    lv_obj_t* rem = theme::button(tile, LV_SYMBOL_BELL, remindersCb, nullptr, false);
    lv_obj_align_to(rem, H.radioBtn, LV_ALIGN_OUT_RIGHT_MID, 10, 0);

    H.status = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_set_width(H.status, 456);
    lv_label_set_long_mode(H.status, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_align(H.status, LV_ALIGN_BOTTOM_LEFT, 12, -8);

    app::onRefresh(tile, refreshHome);
}

}  // namespace pages
