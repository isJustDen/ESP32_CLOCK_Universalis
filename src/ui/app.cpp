// app.cpp — описание модуля в app.h

#include "app.h"

#include <Arduino.h>
#include <time.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/display.h"
#include "services/alarm_radio.h"
#include "ui/fonts.h"
#include "ui/lvgl_port.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace app {

static constexpr int32_t W = 480;
static constexpr int32_t BAR_H = 30;
static constexpr int32_t DOTS_H = 14;
static constexpr int32_t PAGE_H = 320 - BAR_H - DOTS_H;  // 276
static constexpr time_t MIN_VALID_TIME = 1735689600;

// --- Обновления ---------------------------------------------------------------------
struct Entry {
    lv_obj_t* owner;
    void (*fn)();
};
static constexpr int MAX_ENTRIES = 24;
static Entry s_entries[MAX_ENTRIES];

static void ownerDeleted(lv_event_t* e) {
    lv_obj_t* o = static_cast<lv_obj_t*>(lv_event_get_target(e));
    for (Entry& en : s_entries) {
        if (en.owner == o) en = Entry{nullptr, nullptr};
    }
}

void onRefresh(lv_obj_t* owner, void (*fn)()) {
    for (Entry& en : s_entries) {
        if (en.fn == nullptr) {
            en = Entry{owner, fn};
            lv_obj_add_event_cb(owner, ownerDeleted, LV_EVENT_DELETE, nullptr);
            fn();  // сразу показать актуальное
            return;
        }
    }
    Serial.println("Интерфейс: мест для обновлений не хватило (MAX_ENTRIES)");
}

// --- Каркас -------------------------------------------------------------------------
struct PageDef {
    const char* ru;
    const char* en;
    void (*build)(lv_obj_t*);
};
static const PageDef PAGES[] = {
    {"Главная", "Home", pages::buildHome},
    {"Воздух", "Air", pages::buildAir},
    {"Графики", "Charts", pages::buildCharts},
    {"Погода", "Weather", pages::buildWeather},
    {"Прогноз", "Forecast", pages::buildForecast},
    {"Рынки", "Markets", pages::buildMarkets},
    {"Радио", "Radio", pages::buildRadio},
    {"Будильник", "Alarm", pages::buildAlarm},
    {"Таймер", "Timer", pages::buildTimer},
    {"Настройки", "Settings", pages::buildSettings},
};
static constexpr int PAGE_COUNT = sizeof(PAGES) / sizeof(PAGES[0]);

static lv_obj_t* s_tv = nullptr;
static lv_obj_t* s_time = nullptr;
static lv_obj_t* s_title = nullptr;
static lv_obj_t* s_icons = nullptr;
static lv_obj_t* s_dots[PAGE_COUNT] = {};
static lv_obj_t* s_panels[4] = {};
static int s_panelCount = 0;
static bool s_rebuild = false;
static int32_t s_lastEncoder = 0;
static int s_page = 0;
static i18n::Lang s_builtLang = i18n::Lang::Ru;  // на каком языке собран интерфейс

static void showPage(int idx) {
    if (idx < 0 || idx >= PAGE_COUNT) return;
    s_page = idx;
    lv_label_set_text(s_title, i18n::t(PAGES[idx].ru, PAGES[idx].en));
    for (int i = 0; i < PAGE_COUNT; ++i) {
        lv_obj_set_style_bg_color(s_dots[i], i == idx ? theme::accent() : theme::cardHi(), 0);
        lv_obj_set_width(s_dots[i], i == idx ? 18 : 8);
    }
}

static void tileChanged(lv_event_t*) {
    lv_obj_t* tile = lv_tileview_get_tile_active(s_tv);
    showPage(static_cast<int>(lv_obj_get_x(tile) / W));
}

static void updateBar() {
    const state::Snapshot s = state::get();
    const time_t now = time(nullptr);
    if (now >= MIN_VALID_TIME) {
        struct tm t;
        localtime_r(&now, &t);
        lv_label_set_text_fmt(s_time, "%02d:%02d", t.tm_hour, t.tm_min);
    } else {
        lv_label_set_text(s_time, "--:--");
    }
    // Значки справа налево по важности. Цвет Wi‑Fi: бирюзовый — есть, красный — нет.
    const settings::Config cfg = settings::get();
    char icons[48] = "";
    if (cfg.alarm.length() > 0) strcat(icons, LV_SYMBOL_BELL "  ");
    if (s.radioIndex >= 0) strcat(icons, LV_SYMBOL_AUDIO "  ");
    strcat(icons, LV_SYMBOL_WIFI "  ");
    strcat(icons, s.usbPower ? LV_SYMBOL_USB : LV_SYMBOL_BATTERY_2);
    lv_label_set_text(s_icons, icons);
    lv_obj_set_style_text_color(s_icons, s.wifiConnected ? theme::accent()
                                         : s.wifiConfigured ? theme::bad() : theme::muted(), 0);
}

static void buildAll();

// --- Будильник звонит: весь экран — одна большая кнопка «выключить» ---------
// Энкодера может не быть, поэтому выключаем касанием в любом месте.
static lv_obj_t* s_alarmOverlay = nullptr;

static void alarmTouchCb(lv_event_t*) { alarm_radio::stop(); }

static void updateAlarmOverlay() {
    const bool ringing = alarm_radio::ringing();
    if (ringing && s_alarmOverlay == nullptr) {
        lv_obj_t* o = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, W, 320);
        lv_obj_set_style_bg_color(o, theme::bg(), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_clickable(o, true);
        lv_obj_add_event_cb(o, alarmTouchCb, LV_EVENT_CLICKED, nullptr);
        lv_obj_t* icon = theme::label(o, &lv_font_montserrat_48, theme::warn(), LV_SYMBOL_BELL);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 40);
        lv_obj_t* tl = theme::label(o, fonts::huge(), theme::text(), "");
        lv_obj_align(tl, LV_ALIGN_CENTER, 0, 0);
        const time_t now = time(nullptr);
        struct tm t;
        localtime_r(&now, &t);
        lv_label_set_text_fmt(tl, "%02d:%02d", t.tm_hour, t.tm_min);
        lv_obj_t* hint = theme::label(o, fonts::normal(), theme::accent(),
                                      i18n::t("Коснись экрана, чтобы выключить", "Touch the screen to stop"));
        lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -40);
        s_alarmOverlay = o;
    } else if (!ringing && s_alarmOverlay != nullptr) {
        lv_obj_delete(s_alarmOverlay);  // из таймера, не из события кнопки — можно сразу
        s_alarmOverlay = nullptr;
    }
}

// --- Притушение экрана --------------------------------------------------------------
// Через dim минут без касаний яркость падает до dimbri (ночью она и так ниже —
// тогда ничего не меняется). Касание возвращает яркость (ui/lvgl_port).
// Будильник звонит — экран не тушим.
static void updateDim() {
    static uint32_t seenVersion = UINT32_MAX;
    static uint32_t dimAfterMs = 2 * 60000;
    static uint8_t dimLevel = 20;
    if (settings::version() != seenVersion) {
        seenVersion = settings::version();
        const settings::Config cfg = settings::get();
        const long minutes = cfg.dim.length() ? cfg.dim.toInt() : 2;
        dimAfterMs = minutes > 0 ? static_cast<uint32_t>(minutes) * 60000 : 0;
        const long lvl = cfg.dimBri.toInt();
        dimLevel = static_cast<uint8_t>(lvl >= 1 && lvl <= 255 ? lvl : 20);
    }
    if (alarm_radio::ringing()) lvgl_port::poke();
    const bool want = dimAfterMs > 0 && millis() - lvgl_port::lastTouchMs() >= dimAfterMs;
    if (want != display::dimmed()) {
        display::setDimmed(want, dimLevel);
        // Притушили — вернуться на главную (часы), если окна закрыты:
        // на столе в покое должны быть видны время и воздух.
        if (want && s_panelCount == 0 && s_page != 0) {
            lv_tileview_set_tile_by_index(s_tv, 0, 0, LV_ANIM_OFF);
            showPage(0);
        }
    }
}

// --- Короткое сообщение внизу экрана (app::toast) -----------------------------
static char s_toastText[96] = "";
static uint32_t s_toastUntilMs = 0;
static lv_obj_t* s_toast = nullptr;

void toast(const char* text) {
    snprintf(s_toastText, sizeof(s_toastText), "%s", text);
    s_toastUntilMs = millis() + 4000;
    if (s_toast != nullptr) {
        lv_obj_delete(s_toast);
        s_toast = nullptr;
    }
}

// Раз в тик: показать или убрать сообщение.
static void updateToast() {
    if (s_toastText[0] == '\0') return;
    if (static_cast<int32_t>(millis() - s_toastUntilMs) >= 0) {
        if (s_toast != nullptr) lv_obj_delete(s_toast);
        s_toast = nullptr;
        s_toastText[0] = '\0';
        return;
    }
    if (s_toast != nullptr) return;
    s_toast = lv_label_create(lv_layer_top());
    lv_label_set_text(s_toast, s_toastText);
    lv_obj_set_style_text_font(s_toast, fonts::small(), 0);
    lv_obj_set_style_text_color(s_toast, theme::text(), 0);
    lv_obj_set_style_bg_color(s_toast, theme::cardHi(), 0);
    lv_obj_set_style_bg_opa(s_toast, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_toast, 10, 0);
    lv_obj_set_style_radius(s_toast, 10, 0);
    lv_obj_align(s_toast, LV_ALIGN_BOTTOM_MID, 0, -24);
}

// --- Сработало напоминание: текст на весь экран, касание убирает ------------------
static uint32_t s_seenReminderSeq = 0;
static lv_obj_t* s_reminderOverlay = nullptr;

static void reminderTouchCb(lv_event_t*) {
    lv_obj_delete_async(s_reminderOverlay);  // внутри события этого объекта
    s_reminderOverlay = nullptr;
}

static void updateReminderOverlay(const state::Snapshot& s) {
    if (s.reminderSeq == s_seenReminderSeq) return;
    s_seenReminderSeq = s.reminderSeq;
    lvgl_port::poke();  // разбудить притушенный экран
    if (s_reminderOverlay != nullptr) lv_obj_delete(s_reminderOverlay);
    lv_obj_t* o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, W, 320);
    lv_obj_set_style_bg_color(o, theme::bg(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, reminderTouchCb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* icon = theme::label(o, &lv_font_montserrat_48, theme::accent(), LV_SYMBOL_BELL);
    lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 36);
    lv_obj_t* txt = theme::label(o, fonts::large(), theme::text(), s.reminderText);
    lv_obj_set_width(txt, 440);
    lv_label_set_long_mode(txt, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(txt, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(txt, LV_ALIGN_CENTER, 0, 10);
    lv_obj_t* hint = theme::label(o, fonts::small(), theme::muted(),
                                  i18n::t("Коснись экрана, чтобы закрыть", "Touch the screen to close"));
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -24);
    s_reminderOverlay = o;
}

static void tick(lv_timer_t*) {
    if (s_rebuild) {
        s_rebuild = false;
        buildAll();
        return;
    }
    // Энкодер листает страницы, когда окна закрыты.
    const state::Snapshot s = state::get();
    const int32_t step = s.encoderCount - s_lastEncoder;
    s_lastEncoder = s.encoderCount;
    if (step != 0 && s_panelCount == 0) {
        int idx = s_page + (step > 0 ? 1 : -1);
        if (idx >= 0 && idx < PAGE_COUNT) {
            lv_tileview_set_tile_by_index(s_tv, idx, 0, LV_ANIM_ON);
            showPage(idx);
        }
    }
    // Язык поменяли в вебе или монитором порта — пересобрать.
    if (i18n::lang() != s_builtLang) {
        buildAll();
        return;
    }
    updateBar();
    updateAlarmOverlay();
    updateReminderOverlay(s);
    updateToast();
    updateDim();
    for (Entry& en : s_entries) {
        if (en.fn != nullptr) en.fn();
    }
}

static void buildAll() {
    for (Entry& en : s_entries) en = Entry{nullptr, nullptr};
    s_panelCount = 0;
    s_alarmOverlay = nullptr;  // слой сверху очищается ниже
    s_reminderOverlay = nullptr;
    s_toast = nullptr;  // слой сверху очищается ниже, текст остаётся — покажем заново
    lv_obj_t* scr = lv_screen_active();
    lv_obj_clean(lv_layer_top());
    lv_obj_clean(scr);
    i18n::refresh();
    s_builtLang = i18n::lang();
    theme::apply(scr);
    lv_obj_set_scrollable(scr, false);

    // Строка состояния.
    lv_obj_t* bar = theme::box(scr, W, BAR_H);
    lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 0);
    s_time = theme::label(bar, fonts::small(), theme::text(), "--:--");
    lv_obj_align(s_time, LV_ALIGN_LEFT_MID, 10, 0);
    s_title = theme::label(bar, fonts::small(), theme::muted(), "");
    lv_obj_align(s_title, LV_ALIGN_CENTER, 0, 0);
    s_icons = theme::label(bar, &lv_font_montserrat_14, theme::accent(), "");
    lv_obj_align(s_icons, LV_ALIGN_RIGHT_MID, -10, 0);

    // Страницы.
    s_tv = lv_tileview_create(scr);
    lv_obj_set_size(s_tv, W, PAGE_H);
    lv_obj_align(s_tv, LV_ALIGN_TOP_MID, 0, BAR_H);
    lv_obj_set_style_bg_opa(s_tv, LV_OPA_TRANSP, 0);
    lv_obj_set_scrollbar_mode(s_tv, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < PAGE_COUNT; ++i) {
        const lv_dir_t dir = i == 0 ? LV_DIR_RIGHT : i == PAGE_COUNT - 1 ? LV_DIR_LEFT : LV_DIR_HOR;
        lv_obj_t* tile = lv_tileview_add_tile(s_tv, i, 0, dir);
        lv_obj_set_scrollbar_mode(tile, LV_SCROLLBAR_MODE_OFF);
        PAGES[i].build(tile);
    }
    lv_obj_add_event_cb(s_tv, tileChanged, LV_EVENT_VALUE_CHANGED, nullptr);

    // Точки страниц.
    lv_obj_t* dots = theme::box(scr, W, DOTS_H);
    lv_obj_align(dots, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_flex_flow(dots, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(dots, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(dots, 6, 0);
    for (int i = 0; i < PAGE_COUNT; ++i) {
        s_dots[i] = theme::box(dots, 8, 6);
        lv_obj_set_style_radius(s_dots[i], 3, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    }
    lv_tileview_set_tile_by_index(s_tv, s_page, 0, LV_ANIM_OFF);
    showPage(s_page);
    updateBar();
}

void requestRebuild() { s_rebuild = true; }

// --- Окна ---------------------------------------------------------------------------
static void backCb(lv_event_t*) { closePanel(); }

lv_obj_t* openPanel(const char* title) {
    if (s_panelCount >= 4) return nullptr;
    lv_obj_t* p = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, W, 320);
    lv_obj_set_style_bg_color(p, theme::bg(), 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_clickable(p, true);  // нажатия не уходят на страницы под окном
    lv_obj_set_scrollable(p, false);
    s_panels[s_panelCount++] = p;

    lv_obj_t* back = theme::button(p, LV_SYMBOL_LEFT, backCb, nullptr, false);
    lv_obj_set_style_text_font(lv_obj_get_child(back, 0), &lv_font_montserrat_20, 0);
    lv_obj_set_size(back, 56, 44);
    lv_obj_align(back, LV_ALIGN_TOP_LEFT, 8, 6);
    lv_obj_t* t = theme::label(p, fonts::normal(), theme::text(), title);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 76, 14);

    lv_obj_t* content = lv_obj_create(p);
    lv_obj_remove_style_all(content);
    lv_obj_set_size(content, W, 320 - 56);
    lv_obj_align(content, LV_ALIGN_TOP_LEFT, 0, 56);
    lv_obj_set_style_pad_hor(content, 12, 0);
    lv_obj_set_style_pad_bottom(content, 12, 0);
    lv_obj_set_style_pad_row(content, 10, 0);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(content, LV_DIR_VER);
    return content;
}

void closePanel() {
    if (s_panelCount == 0) return;
    lv_obj_t* p = s_panels[--s_panelCount];
    lv_obj_delete_async(p);  // асинхронно: кнопка «Назад» ещё внутри своего события
}

void build() {
    fonts::begin();
    i18n::refresh();
    buildAll();
    s_lastEncoder = state::get().encoderCount;
    s_seenReminderSeq = state::get().reminderSeq;  // старые сработки не показывать
    lv_timer_create(tick, 500, nullptr);
    // Начальная яркость: настройка bri (ночной режим поправит сам).
    const int bri = settings::get().bri.toInt();
    display::setBrightness(static_cast<uint8_t>(bri >= 5 && bri <= 255 ? bri : 200));
}

}  // namespace app
