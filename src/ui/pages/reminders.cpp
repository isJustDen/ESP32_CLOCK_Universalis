// =============================================================================
//  Окно «Напоминания»: список, удаление, новое с экрана
// =============================================================================
//  Открывается кнопкой 🔔 на главной. В списке — время и текст, крестик
//  удаляет. «Добавить»: барабаны часы/минуты, текст экранной клавиатурой
//  (можно пустым — будет «Напоминание»). Время — ближайшее такое: если
//  18:30 уже прошло, то завтра. Сработка — на весь экран (ui/app) и в бот.
// =============================================================================

#include <Arduino.h>
#include <time.h>

#include "core/i18n.h"
#include "reminder.h"
#include "services/reminders.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr time_t MIN_VALID_TIME = 1735689600;

static struct {
    lv_obj_t* list;
    int shownCount;
    uint32_t shownFirst;
    lv_obj_t* hour;
    lv_obj_t* minute;
    lv_obj_t* text;
} RM;

static void fillList();

static void deleteCb(lv_event_t* e) {
    reminders::remove(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
    RM.shownCount = -1;  // перерисовать в refresh (не внутри события удаляемой кнопки)
}

static void fillList() {
    lv_obj_clean(RM.list);
    reminders::Item items[reminders::MAX];
    const int n = reminders::list(items, reminders::MAX);
    RM.shownCount = n;
    RM.shownFirst = n > 0 ? items[0].when : 0;
    if (n == 0) {
        theme::label(RM.list, fonts::small(), theme::muted(),
                     t("Напоминаний нет. Из бота: /remind 18:30 текст", "No reminders. From the bot: /remind 18:30 text"));
        return;
    }
    for (int i = 0; i < n; ++i) {
        lv_obj_t* row = theme::cardBox(RM.list, 456, 52);
        lv_obj_set_style_pad_ver(row, 4, 0);
        const time_t w = items[i].when;
        struct tm lt;
        localtime_r(&w, &lt);
        lv_obj_t* tl = theme::label(row, fonts::small(), theme::accent(), "");
        lv_label_set_text_fmt(tl, "%02d.%02d  %02d:%02d", lt.tm_mday, lt.tm_mon + 1, lt.tm_hour, lt.tm_min);
        lv_obj_align(tl, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t* txt = theme::label(row, fonts::small(), theme::text(), items[i].text);
        lv_obj_set_width(txt, 230);
        lv_label_set_long_mode(txt, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_align(txt, LV_ALIGN_LEFT_MID, 130, 0);
        lv_obj_t* del = theme::button(row, LV_SYMBOL_CLOSE, deleteCb, reinterpret_cast<void*>(static_cast<intptr_t>(i)), false);
        lv_obj_set_size(del, 48, 40);
        lv_obj_set_style_min_height(del, 40, 0);
        lv_obj_align(del, LV_ALIGN_RIGHT_MID, 0, 0);
    }
}

// Список меняется и без экрана (бот, сработка) — сверяем раз в 0,5 с.
static void refreshReminders() {
    reminders::Item items[reminders::MAX];
    const int count = reminders::list(items, reminders::MAX);
    const uint32_t firstWhen = count > 0 ? items[0].when : 0;
    if (count != RM.shownCount || firstWhen != RM.shownFirst) fillList();
}

// --- Добавить -----------------------------------------------------------------------
static void addCb(lv_event_t*) {
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME) return;
    struct tm lt;
    localtime_r(&now, &lt);
    // Барабан минут идёт шагом 5: номер строки x 5 = минуты.
    const int minute = lv_roller_get_selected(RM.hour) * 60 + lv_roller_get_selected(RM.minute) * 5;
    const int64_t when = reminder::atMinute(minute, now, lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec);
    reminders::add(static_cast<uint32_t>(when), lv_textarea_get_text(RM.text));
    app::closePanel();  // окно «Добавить»; список обновится сам
}

static lv_obj_t* smallRoller(lv_obj_t* parent, const char* opts, int sel) {
    lv_obj_t* r = lv_roller_create(parent);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_INFINITE);
    lv_roller_set_visible_row_count(r, 2);
    lv_obj_set_width(r, 66);
    lv_obj_set_style_text_font(r, fonts::small(), 0);
    lv_obj_set_style_bg_color(r, theme::card(), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_bg_color(r, theme::accent(), LV_PART_SELECTED);
    lv_roller_set_selected(r, sel, LV_ANIM_OFF);
    return r;
}

static void openAdd(lv_event_t*) {
    lv_obj_t* c = app::openPanel(t("Новое напоминание", "New reminder"));
    if (c == nullptr) return;
    if (time(nullptr) < MIN_VALID_TIME) {
        theme::label(c, fonts::small(), theme::warn(),
                     t("Сначала выставь время: Настройки → Время и дата", "Set the time first: Settings → Time and date"));
        return;
    }
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(c, 6, 0);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    static char hours[24 * 3], minutes[12 * 3];
    if (hours[0] == '\0') {
        char* p = hours;
        for (int h = 0; h < 24; ++h) p += sprintf(p, h ? "\n%02d" : "%02d", h);
        p = minutes;
        for (int m = 0; m < 60; m += 5) p += sprintf(p, m ? "\n%02d" : "%02d", m);
    }
    // Начально — через час, минуты кратны 5.
    const time_t soon = time(nullptr) + 3600;
    struct tm lt;
    localtime_r(&soon, &lt);
    RM.hour = smallRoller(c, hours, lt.tm_hour);
    RM.minute = smallRoller(c, minutes, lt.tm_min / 5);
    RM.text = lv_textarea_create(c);
    lv_textarea_set_one_line(RM.text, true);
    lv_textarea_set_max_length(RM.text, reminders::TEXT_SIZE - 1);
    lv_textarea_set_placeholder_text(RM.text, t("Текст", "Text"));
    lv_obj_set_width(RM.text, 186);
    lv_obj_set_style_text_font(RM.text, fonts::small(), 0);
    lv_obj_set_style_bg_color(RM.text, theme::card(), 0);
    lv_obj_t* ok = theme::button(c, LV_SYMBOL_OK, addCb);
    lv_obj_set_width(ok, 60);

    lv_obj_t* kb = lv_keyboard_create(lv_obj_get_parent(c));
    lv_obj_set_size(kb, 480, 170);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(kb, theme::bg(), 0);
    lv_obj_set_style_bg_color(kb, theme::cardHi(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, theme::text(), LV_PART_ITEMS);
    lv_keyboard_set_textarea(kb, RM.text);
    lv_obj_add_event_cb(kb, addCb, LV_EVENT_READY, nullptr);
    lv_obj_add_state(RM.text, LV_STATE_FOCUSED);
}

void openReminders() {
    lv_obj_t* c = app::openPanel(t("Напоминания", "Reminders"));
    if (c == nullptr) return;
    lv_obj_t* add = theme::button(c, t(LV_SYMBOL_PLUS "  Добавить", LV_SYMBOL_PLUS "  Add"), openAdd);
    lv_obj_set_width(add, 456);
    RM.list = theme::box(c, 456, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(RM.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(RM.list, 6, 0);
    RM.shownCount = -1;
    app::onRefresh(c, refreshReminders);
}

}  // namespace pages
