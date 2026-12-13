// =============================================================================
//  Будильник: время барабанами, дни кнопками, станция, включатель
// =============================================================================
//  Всё сохраняется кнопкой «Сохранить» в настройки alarm, alarmdays,
//  alarmst — те же, что в боте (/alarm) и на веб-странице.
//  Когда будильник звонит, вверху крупно «Звонит» и кнопка «Выключить».
// =============================================================================

#include <Arduino.h>
#include <stdio.h>

#include "alarm_clock.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "services/alarm_radio.h"
#include "services/audio.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static struct {
    lv_obj_t* onSwitch;
    lv_obj_t* hour;
    lv_obj_t* minute;
    lv_obj_t* day[7];      // 0 = понедельник ... 6 = воскресенье
    lv_obj_t* station;
    lv_obj_t* status;
    lv_obj_t* stopBtn;
} AL;

static void refreshAlarm() {
    const bool ringing = alarm_radio::ringing();
    if (ringing) {
        lv_obj_set_hidden(AL.stopBtn, false);
        lv_label_set_text(AL.status, t("Звонит!", "Ringing!"));
        lv_obj_set_style_text_color(AL.status, theme::warn(), 0);
        return;
    }
    lv_obj_set_hidden(AL.stopBtn, true);
    const settings::Config cfg = settings::get();
    lv_obj_set_style_text_color(AL.status, theme::muted(), 0);
    if (cfg.alarm.length() == 0) {
        lv_label_set_text(AL.status, t("Выключен", "Off"));
    } else {
        lv_label_set_text_fmt(AL.status, t("Включён: %s", "On: %s"), cfg.alarm.c_str());
    }
}

static void saveCb(lv_event_t*) {
    char time[8];
    snprintf(time, sizeof(time), "%d:%02d", (int)lv_roller_get_selected(AL.hour),
             (int)lv_roller_get_selected(AL.minute));
    char days[8] = "";
    int n = 0;
    for (int i = 0; i < 7; ++i) {
        if (lv_obj_has_state(AL.day[i], LV_STATE_CHECKED)) days[n++] = static_cast<char>('1' + i);
    }
    days[n] = '\0';
    const bool on = lv_obj_has_state(AL.onSwitch, LV_STATE_CHECKED);
    settings::set("alarm", on ? String(time) : String());
    settings::set("alarmdays", n == 7 ? String() : String(days));  // все дни = пусто
    settings::set("alarmst", String(lv_dropdown_get_selected(AL.station) + 1));
    lv_label_set_text(AL.status, t("Сохранено", "Saved"));
}

static void stopCb(lv_event_t*) { alarm_radio::stop(); }

void buildAlarm(lv_obj_t* tile) {
    const settings::Config cfg = settings::get();
    const alarm_clock::Rule rule = alarm_clock::parse(cfg.alarm.c_str(), cfg.alarmDays.c_str());

    // Время: два барабана.
    lv_obj_t* tcard = theme::cardBox(tile, 196, 196);
    lv_obj_align(tcard, LV_ALIGN_TOP_LEFT, 12, 4);
    static char hours[24 * 3], minutes[60 * 3];
    if (hours[0] == '\0') {
        char* p = hours;
        for (int h = 0; h < 24; ++h) p += sprintf(p, h ? "\n%02d" : "%02d", h);
        p = minutes;
        for (int m = 0; m < 60; ++m) p += sprintf(p, m ? "\n%02d" : "%02d", m);
    }
    AL.hour = lv_roller_create(tcard);
    lv_roller_set_options(AL.hour, hours, LV_ROLLER_MODE_INFINITE);
    AL.minute = lv_roller_create(tcard);
    lv_roller_set_options(AL.minute, minutes, LV_ROLLER_MODE_INFINITE);
    for (lv_obj_t* r : {AL.hour, AL.minute}) {
        lv_roller_set_visible_row_count(r, 3);
        lv_obj_set_width(r, 78);
        lv_obj_set_style_text_font(r, fonts::large(), 0);
        lv_obj_set_style_bg_color(r, theme::card(), 0);
        lv_obj_set_style_border_width(r, 0, 0);
        lv_obj_set_style_text_color(r, theme::muted(), 0);
        lv_obj_set_style_bg_color(r, theme::accent(), LV_PART_SELECTED);
        lv_obj_set_style_text_color(r, lv_color_hex(0x06201D), LV_PART_SELECTED);
    }
    lv_obj_align(AL.hour, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_align(AL.minute, LV_ALIGN_RIGHT_MID, 0, 0);
    const int startMin = rule.enabled ? rule.minute : 7 * 60;
    lv_roller_set_selected(AL.hour, startMin / 60, LV_ANIM_OFF);
    lv_roller_set_selected(AL.minute, startMin % 60, LV_ANIM_OFF);

    // Справа: включатель, дни, станция.
    lv_obj_t* right = theme::box(tile, 252, 250);
    lv_obj_align(right, LV_ALIGN_TOP_RIGHT, -12, 4);

    AL.onSwitch = lv_switch_create(right);
    lv_obj_set_style_bg_color(AL.onSwitch, theme::accent(), static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    if (rule.enabled) lv_obj_add_state(AL.onSwitch, LV_STATE_CHECKED);
    lv_obj_align(AL.onSwitch, LV_ALIGN_TOP_LEFT, 0, 4);
    AL.status = theme::label(right, fonts::small(), theme::muted(), "");
    lv_obj_align(AL.status, LV_ALIGN_TOP_LEFT, 70, 8);

    lv_obj_t* days = theme::box(right, 252, 76);
    lv_obj_align(days, LV_ALIGN_TOP_LEFT, 0, 44);
    lv_obj_set_flex_flow(days, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(days, 4, 0);
    const uint8_t mask = rule.enabled ? rule.daysMask : 0x1F;
    for (int i = 0; i < 7; ++i) {
        const int tmWday = (i + 1) % 7;  // пн=1 ... вс=0
        lv_obj_t* b = theme::button(days, i18n::weekdayShort(tmWday), nullptr, nullptr, false);
        lv_obj_set_size(b, 58, 34);
        lv_obj_set_style_min_height(b, 34, 0);
        lv_obj_set_checkable(b, true);
        lv_obj_set_style_bg_color(b, theme::accent(), LV_STATE_CHECKED);
        if ((mask >> i) & 1) lv_obj_add_state(b, LV_STATE_CHECKED);
        AL.day[i] = b;
    }

    AL.station = lv_dropdown_create(right);
    lv_obj_set_width(AL.station, 252);
    lv_obj_align(AL.station, LV_ALIGN_TOP_LEFT, 0, 126);
    lv_obj_set_style_text_font(AL.station, fonts::small(), 0);
    lv_obj_set_style_bg_color(AL.station, theme::cardHi(), 0);
    lv_obj_set_style_border_width(AL.station, 0, 0);
    String opts;
    for (int i = 0; i < audio::stationCount(); ++i) {
        char name[32];
        audio::stationName(i, name, sizeof(name));
        if (i) opts += "\n";
        opts += name;
    }
    lv_dropdown_set_options(AL.station, opts.c_str());
    const int st = cfg.alarmStation.toInt();
    if (st >= 1 && st <= audio::stationCount()) lv_dropdown_set_selected(AL.station, st - 1);
    lv_obj_t* list = lv_dropdown_get_list(AL.station);
    lv_obj_set_style_text_font(list, fonts::small(), 0);

    lv_obj_t* save = theme::button(right, t("Сохранить", "Save"), saveCb);
    lv_obj_set_width(save, 252);
    lv_obj_align(save, LV_ALIGN_TOP_LEFT, 0, 180);

    AL.stopBtn = theme::button(tile, t("Выключить будильник", "Stop alarm"), stopCb);
    lv_obj_set_width(AL.stopBtn, 196);
    lv_obj_align(AL.stopBtn, LV_ALIGN_BOTTOM_LEFT, 12, -6);
    lv_obj_set_style_bg_color(AL.stopBtn, theme::warn(), 0);

    app::onRefresh(tile, refreshAlarm);
}

}  // namespace pages
