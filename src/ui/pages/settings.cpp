// =============================================================================
//  Настройки: Wi‑Fi, время, язык, экран и лента, об устройстве
// =============================================================================
//  Страница — сетка крупных плиток (список TILES внизу файла). Плитка
//  открывает окно поверх страниц. Сюда будут добавляться новые настройки:
//  одна строка в TILES + функция окна.
//  Язык переключается прямо на плитке (RU / EN), интерфейс пересобирается.
//  Остальные настройки (ключи, Telegram, голос) — на веб-странице: вводить
//  длинные ключи на экране неудобно.
// =============================================================================

#include <Arduino.h>
#include <WiFi.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/display.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

// --- Экран и лента ------------------------------------------------------------------
static lv_obj_t* s_briDay = nullptr;
static lv_obj_t* s_briNight = nullptr;
static lv_obj_t* s_nightFrom = nullptr;
static lv_obj_t* s_nightTo = nullptr;
static lv_obj_t* s_leds = nullptr;

static lv_obj_t* slider(lv_obj_t* parent, int lo, int hi, int value) {
    lv_obj_t* s = lv_slider_create(parent);
    lv_obj_set_width(s, 420);
    lv_slider_set_range(s, lo, hi);
    lv_slider_set_value(s, value, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, theme::accent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, theme::accent(), LV_PART_KNOB);
    lv_obj_set_style_margin_hor(s, 10, 0);
    return s;
}

static lv_obj_t* hourRoller(lv_obj_t* parent, int value) {
    static char hours[24 * 3];
    if (hours[0] == '\0') {
        char* p = hours;
        for (int h = 0; h < 24; ++h) p += sprintf(p, h ? "\n%02d" : "%02d", h);
    }
    lv_obj_t* r = lv_roller_create(parent);
    lv_roller_set_options(r, hours, LV_ROLLER_MODE_INFINITE);
    lv_roller_set_visible_row_count(r, 2);
    lv_obj_set_width(r, 80);
    lv_obj_set_style_bg_color(r, theme::card(), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_bg_color(r, theme::accent(), LV_PART_SELECTED);
    lv_roller_set_selected(r, value, LV_ANIM_OFF);
    return r;
}

static void briLiveCb(lv_event_t* e) {
    display::setBrightness(static_cast<uint8_t>(lv_slider_get_value(
        static_cast<lv_obj_t*>(lv_event_get_target(e)))));
}

static void screenSaveCb(lv_event_t*) {
    settings::set("bri", String(lv_slider_get_value(s_briDay)));
    settings::set("nightbri", String(lv_slider_get_value(s_briNight)));
    const int from = lv_roller_get_selected(s_nightFrom), to = lv_roller_get_selected(s_nightTo);
    settings::set("night", from == to ? String() : String(from) + "-" + String(to));
    settings::set("leds", String(lv_slider_get_value(s_leds)));
    app::closePanel();
}

static void openScreen() {
    lv_obj_t* c = app::openPanel(t("Экран и лента", "Display and LED strip"));
    if (c == nullptr) return;
    const settings::Config cfg = settings::get();
    const int day = cfg.bri.toInt() >= 5 ? cfg.bri.toInt() : 200;
    const int night = cfg.nightBri.toInt() >= 1 ? cfg.nightBri.toInt() : 8;

    theme::label(c, fonts::small(), theme::muted(), t("Яркость днём", "Day brightness"));
    s_briDay = slider(c, 5, 255, day);
    lv_obj_add_event_cb(s_briDay, briLiveCb, LV_EVENT_VALUE_CHANGED, nullptr);
    theme::label(c, fonts::small(), theme::muted(), t("Яркость ночью", "Night brightness"));
    s_briNight = slider(c, 1, 255, night);

    theme::label(c, fonts::small(), theme::muted(),
                 t("Ночь: с какого по какой час (одинаковые — без ночного режима)",
                   "Night: from hour to hour (same = no night mode)"));
    lv_obj_t* row = theme::box(c, 440, 84);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 16, 0);
    int from = 0, to = 0;
    if (sscanf(cfg.night.c_str(), "%d-%d", &from, &to) != 2) { from = 0; to = 0; }
    s_nightFrom = hourRoller(row, from);
    theme::label(row, fonts::large(), theme::muted(), "→");
    s_nightTo = hourRoller(row, to);

    theme::label(c, fonts::small(), theme::muted(),
                 t("Светодиодов в ленте (0 — лента выключена)", "LEDs in the strip (0 = off)"));
    s_leds = slider(c, 0, 60, cfg.leds.toInt());

    lv_obj_t* save = theme::button(c, t("Сохранить", "Save"), screenSaveCb);
    lv_obj_set_width(save, 440);
}

// --- Об устройстве ------------------------------------------------------------------
static lv_obj_t* s_about = nullptr;

static void refreshAbout() {
    const state::Snapshot s = state::get();
    lv_label_set_text_fmt(
        s_about,
        t("Веб-страница:  http://%s  (aegisdesk.local)\n"
          "Wi‑Fi:  %s, %d дБм\n"
          "Питание:  %s\n"
          "Работает:  %lu ч %lu мин\n"
          "Память:  SRAM %lu КБ, PSRAM %lu КБ свободно\n"
          "Энкодер %ld, камера %s, микрофон %s",
          "Web page:  http://%s  (aegisdesk.local)\n"
          "Wi‑Fi:  %s, %d dBm\n"
          "Power:  %s\n"
          "Uptime:  %lu h %lu min\n"
          "Memory:  SRAM %lu KB, PSRAM %lu KB free\n"
          "Encoder %ld, camera %s, microphone %s"),
        s.ip[0] ? s.ip : "—", s.wifiConnected ? WiFi.SSID().c_str() : t("нет", "none"), s.wifiRssi,
        s.usbPower ? "USB" : t("аккумулятор", "battery"),
        (unsigned long)(millis() / 3600000UL), (unsigned long)(millis() / 60000UL % 60),
        (unsigned long)(ESP.getFreeHeap() / 1024), (unsigned long)(ESP.getFreePsram() / 1024),
        (long)s.encoderCount, s.camSwitchOn ? t("вкл", "on") : t("выкл", "off"),
        s.micSwitchOn ? t("вкл", "on") : t("выкл", "off"));
}

static void openAbout() {
    lv_obj_t* c = app::openPanel(t("Об устройстве", "About"));
    if (c == nullptr) return;
    s_about = theme::label(c, fonts::small(), theme::text(), "");
    lv_obj_set_style_text_line_space(s_about, 8, 0);
    lv_obj_t* hint = theme::label(c, fonts::small(), theme::muted(),
                                  t("Ключи, Telegram, голос, камера — на веб-странице.",
                                    "Keys, Telegram, voice, camera — on the web page."));
    (void)hint;
    app::onRefresh(c, refreshAbout);
}

// --- Плитки -------------------------------------------------------------------------
static void langCb(lv_event_t* e) {
    const bool toEn = lv_event_get_user_data(e) != nullptr;
    if (toEn != i18n::en()) {
        settings::set("lang", toEn ? "en" : "ru");
        app::requestRebuild();
    }
}

// Плитки страницы «Настройки». Новая настройка = новая строка здесь
// и функция, которая открывает её окно (app::openPanel + элементы).
// Порядок в списке = порядок на экране. Не влезают — страница прокручивается.
struct SettingsTile {
    const char* symbol;  // значок LV_SYMBOL_...
    const char* ru;
    const char* en;
    void (*open)();
};
static const SettingsTile TILES[] = {
    {LV_SYMBOL_WIFI, "Wi‑Fi", "Wi‑Fi", openWifi},
    {LV_SYMBOL_BELL, "Время и дата", "Time and date", openTime},
    {LV_SYMBOL_IMAGE, "Экран и лента", "Display, LED strip", openScreen},
    {LV_SYMBOL_SETTINGS, "Об устройстве", "About", openAbout},
};

static void tileCb(lv_event_t* e) {
    const SettingsTile* tile = static_cast<const SettingsTile*>(lv_event_get_user_data(e));
    tile->open();
}

static void tileButton(lv_obj_t* parent, const SettingsTile& tile) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_set_size(b, 220, 72);
    lv_obj_set_style_bg_color(b, theme::card(), 0);
    lv_obj_set_style_bg_color(b, theme::cardHi(), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t* icon = theme::label(b, &lv_font_montserrat_28, theme::accent(), tile.symbol);
    lv_obj_align(icon, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t* l = theme::label(b, fonts::small(), theme::text(), i18n::t(tile.ru, tile.en));
    lv_obj_set_width(l, 150);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 48, 0);
    lv_obj_add_event_cb(b, tileCb, LV_EVENT_CLICKED, const_cast<SettingsTile*>(&tile));
}

void buildSettings(lv_obj_t* tile) {
    // Сетка плиток прокручивается вверх-вниз, когда пунктов станет много.
    lv_obj_t* grid = lv_obj_create(tile);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, 480, 270);
    lv_obj_align(grid, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_set_style_pad_hor(grid, 12, 0);
    lv_obj_set_style_pad_bottom(grid, 8, 0);
    lv_obj_set_style_pad_gap(grid, 12, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scroll_dir(grid, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(grid, LV_SCROLLBAR_MODE_ACTIVE);

    // Язык: два переключателя прямо на странице, первой строкой.
    lv_obj_t* lang = theme::cardBox(grid, 452, 60);
    lv_obj_t* ll = theme::label(lang, fonts::small(), theme::muted(), t("Язык", "Language"));
    lv_obj_align(ll, LV_ALIGN_LEFT_MID, 4, 0);
    lv_obj_t* ru = theme::button(lang, "Русский", langCb, nullptr, !i18n::en());
    lv_obj_align(ru, LV_ALIGN_RIGHT_MID, -130, 0);
    lv_obj_t* en = theme::button(lang, "English", langCb, reinterpret_cast<void*>(1), i18n::en());
    lv_obj_align(en, LV_ALIGN_RIGHT_MID, 0, 0);

    for (const SettingsTile& tl : TILES) tileButton(grid, tl);
}

}  // namespace pages
