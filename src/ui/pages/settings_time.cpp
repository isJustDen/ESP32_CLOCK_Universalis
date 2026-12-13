// =============================================================================
//  Окно «Время и дата»: барабаны и часовой пояс
// =============================================================================
//  Барабаны: день, месяц, год, часы, минуты. Список поясов — частые для
//  Казахстана и соседей (с 2024 года весь Казахстан UTC+5).
//  «Сохранить» ставит время ESP32 и записывает его в DS3231: после
//  выключения часы идут дальше. Когда есть интернет, время всё равно
//  сверяется с NTP — ручная установка нужна без сети.
// =============================================================================

#include <Arduino.h>
#include <stdio.h>
#include <sys/time.h>
#include <time.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/rtc_ds3231.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr int YEAR_FROM = 2025;
static constexpr int YEAR_COUNT = 15;

// Пояса: подпись и строка POSIX (знак в POSIX обратный: UTC+5 = «<+05>-5»).
struct Zone {
    const char* label;
    const char* posix;
};
static const Zone ZONES[] = {
    {"UTC+5  Казахстан / Kazakhstan", "<+05>-5"},
    {"UTC+3  Москва / Moscow", "MSK-3"},
    {"UTC+4  Самара / Samara", "<+04>-4"},
    {"UTC+5  Екатеринбург / Yekaterinburg", "<+05>-5"},
    {"UTC+6  Омск, Бишкек / Omsk, Bishkek", "<+06>-6"},
    {"UTC+7  Новосибирск / Novosibirsk", "<+07>-7"},
    {"UTC+5  Ташкент / Tashkent", "<+05>-5"},
    {"UTC+2  Киев / Kyiv", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"UTC+1  Берлин / Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"UTC+0  Лондон / London", "GMT0BST,M3.5.0/1,M10.5.0"},
};
static constexpr int ZONE_COUNT = sizeof(ZONES) / sizeof(ZONES[0]);

static struct {
    lv_obj_t* day;
    lv_obj_t* month;
    lv_obj_t* year;
    lv_obj_t* hour;
    lv_obj_t* minute;
    lv_obj_t* zone;
    lv_obj_t* result;
} TM;

static lv_obj_t* roller(lv_obj_t* parent, const char* options, int width, int selected) {
    lv_obj_t* r = lv_roller_create(parent);
    lv_roller_set_options(r, options, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, width);
    lv_obj_set_style_text_font(r, fonts::small(), 0);
    lv_obj_set_style_bg_color(r, theme::card(), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_text_color(r, theme::muted(), 0);
    lv_obj_set_style_bg_color(r, theme::accent(), LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, lv_color_hex(0x06201D), LV_PART_SELECTED);
    lv_roller_set_selected(r, selected, LV_ANIM_OFF);
    return r;
}

static void saveCb(lv_event_t*) {
    // Сначала пояс: от него зависит, как «местное» время станет UTC.
    const int z = lv_dropdown_get_selected(TM.zone);
    if (z >= 0 && z < ZONE_COUNT && settings::get().tz != ZONES[z].posix) {
        settings::set("tz", ZONES[z].posix);
    }
    struct tm tmv = {};
    tmv.tm_mday = lv_roller_get_selected(TM.day) + 1;
    tmv.tm_mon = lv_roller_get_selected(TM.month);
    tmv.tm_year = YEAR_FROM + lv_roller_get_selected(TM.year) - 1900;
    tmv.tm_hour = lv_roller_get_selected(TM.hour);
    tmv.tm_min = lv_roller_get_selected(TM.minute);
    tmv.tm_isdst = -1;
    const time_t utc = mktime(&tmv);  // местное -> UTC по поясу из настроек
    if (utc < 0) {
        lv_label_set_text(TM.result, t("Такой даты нет", "Invalid date"));
        return;
    }
    const struct timeval tv = {utc, 0};
    settimeofday(&tv, nullptr);
    const bool rtcOk = rtc_ds3231::saveSystemTime();
    state::modify([](state::Snapshot& s) { s.rtcTimeValid = true; });
    Serial.println("Экран: время выставлено вручную");
    lv_label_set_text(TM.result, rtcOk ? t("Сохранено, DS3231 тоже", "Saved, DS3231 too")
                                       : t("Сохранено (DS3231 не ответил)", "Saved (DS3231 did not answer)"));
}

void openTime() {
    lv_obj_t* c = app::openPanel(t("Время и дата", "Time and date"));
    if (c == nullptr) return;

    // Текущее местное время — начальные значения барабанов.
    time_t now = time(nullptr);
    struct tm cur;
    localtime_r(&now, &cur);
    if (cur.tm_year + 1900 < YEAR_FROM) {
        cur = {};
        cur.tm_year = YEAR_FROM - 1900 + 1;
        cur.tm_mday = 1;
        cur.tm_hour = 12;
    }
    static char days[31 * 3], years[YEAR_COUNT * 5], hours[24 * 3], minutes[60 * 3];
    if (days[0] == '\0') {
        char* p = days;
        for (int d = 1; d <= 31; ++d) p += sprintf(p, d > 1 ? "\n%d" : "%d", d);
        p = years;
        for (int y = 0; y < YEAR_COUNT; ++y) p += sprintf(p, y ? "\n%d" : "%d", YEAR_FROM + y);
        p = hours;
        for (int h = 0; h < 24; ++h) p += sprintf(p, h ? "\n%02d" : "%02d", h);
        p = minutes;
        for (int m = 0; m < 60; ++m) p += sprintf(p, m ? "\n%02d" : "%02d", m);
    }
    static char months[12 * 16];
    char* p = months;
    for (int m = 0; m < 12; ++m) {
        // Короткие названия месяцев из полных: первые 3 буквы (UTF-8: кириллица по 2 байта).
        const char* name = i18n::monthGenitive(m);
        const int bytes = i18n::en() ? 3 : 6;
        p += sprintf(p, m ? "\n%.*s" : "%.*s", bytes, name);
    }

    lv_obj_t* row = theme::box(c, 456, 120);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 6, 0);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    TM.day = roller(row, days, 62, cur.tm_mday - 1);
    TM.month = roller(row, months, 82, cur.tm_mon);
    TM.year = roller(row, years, 88, cur.tm_year + 1900 - YEAR_FROM);
    theme::label(row, fonts::normal(), theme::muted(), " ");
    TM.hour = roller(row, hours, 62, cur.tm_hour);
    theme::label(row, fonts::normal(), theme::muted(), ":");
    TM.minute = roller(row, minutes, 62, cur.tm_min);

    TM.zone = lv_dropdown_create(c);
    lv_obj_set_width(TM.zone, 456);
    lv_obj_set_style_text_font(TM.zone, fonts::small(), 0);
    lv_obj_set_style_bg_color(TM.zone, theme::cardHi(), 0);
    lv_obj_set_style_border_width(TM.zone, 0, 0);
    String opts;
    int sel = 0;
    const String tz = settings::get().tz;
    for (int i = 0; i < ZONE_COUNT; ++i) {
        if (i) opts += "\n";
        opts += ZONES[i].label;
        if (tz == ZONES[i].posix && sel == 0) sel = i;
    }
    lv_dropdown_set_options(TM.zone, opts.c_str());
    lv_dropdown_set_selected(TM.zone, sel);
    lv_obj_set_style_text_font(lv_dropdown_get_list(TM.zone), fonts::small(), 0);

    lv_obj_t* save = theme::button(c, t("Сохранить", "Save"), saveCb);
    lv_obj_set_width(save, 456);
    TM.result = theme::label(c, fonts::small(), theme::muted(),
                             t("С интернетом время сверяется само (NTP).",
                               "With internet the time syncs itself (NTP)."));
}

}  // namespace pages
