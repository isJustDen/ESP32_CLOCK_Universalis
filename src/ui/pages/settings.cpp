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
#include "services/ota_github.h"
#include "services/restart.h"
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
static lv_obj_t* s_dim = nullptr;
static lv_obj_t* s_dimLabel = nullptr;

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
    settings::set("dim", String(lv_slider_get_value(s_dim)));
    app::closePanel();
}

static void dimLabelCb(lv_event_t*) {
    const int m = lv_slider_get_value(s_dim);
    if (m == 0) {
        lv_label_set_text(s_dimLabel, t("Притушать экран: никогда", "Dim the screen: never"));
    } else {
        lv_label_set_text_fmt(s_dimLabel, t("Притушать экран через %d мин без касаний",
                                            "Dim the screen after %d min without touch"), m);
    }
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

    s_dimLabel = theme::label(c, fonts::small(), theme::muted(), "");
    s_dim = slider(c, 0, 30, cfg.dim.length() ? cfg.dim.toInt() : 2);
    lv_obj_add_event_cb(s_dim, dimLabelCb, LV_EVENT_VALUE_CHANGED, nullptr);
    dimLabelCb(nullptr);

    lv_obj_t* save = theme::button(c, t("Сохранить", "Save"), screenSaveCb);
    lv_obj_set_width(save, 440);
}

// --- Камера и микрофон --------------------------------------------------------------
// Без PCF8574 тумблеров нет — включаем здесь (настройки cam и mic).
// С тумблерами переключатели только показывают их положение.
static lv_obj_t* s_camSw = nullptr;
static lv_obj_t* s_micSw = nullptr;

static void privacyCb(lv_event_t* e) {
    lv_obj_t* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
    const bool on = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (sw == s_camSw) settings::set("cam", on ? "1" : "");
    else settings::set("mic", on ? "" : "0");
}

static void refreshPrivacy() {
    const state::Snapshot s = state::get();
    // Не дёргать переключатель, пока палец на нём.
    if (!lv_obj_has_state(s_camSw, LV_STATE_PRESSED)) {
        lv_obj_set_state(s_camSw, LV_STATE_CHECKED, s.camSwitchOn);
    }
    if (!lv_obj_has_state(s_micSw, LV_STATE_PRESSED)) {
        lv_obj_set_state(s_micSw, LV_STATE_CHECKED, s.micSwitchOn);
    }
}

static lv_obj_t* switchRow(lv_obj_t* parent, const char* title, const char* hint) {
    lv_obj_t* card = theme::cardBox(parent, 456, 76);
    lv_obj_t* l = theme::label(card, fonts::normal(), theme::text(), title);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t* h = theme::label(card, fonts::small(), theme::muted(), hint);
    lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    lv_obj_t* sw = lv_switch_create(card);
    lv_obj_set_size(sw, 64, 34);
    lv_obj_set_style_bg_color(sw, theme::accent(),
                              static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(sw, privacyCb, LV_EVENT_VALUE_CHANGED, nullptr);
    return sw;
}

static void openPrivacy() {
    lv_obj_t* c = app::openPanel(t("Камера и микрофон", "Camera and microphone"));
    if (c == nullptr) return;
    s_camSw = switchRow(c, t("Камера", "Camera"), t("видео на порту 81, фото в боте", "video on port 81, bot photos"));
    s_micSw = switchRow(c, t("Микрофон", "Microphone"), t("слово-активатор и вопросы голосом", "wake word and voice questions"));
    if (state::get().hasExpander) {
        // Есть тумблеры — они главные, экран только показывает.
        lv_obj_add_state(s_camSw, LV_STATE_DISABLED);
        lv_obj_add_state(s_micSw, LV_STATE_DISABLED);
        theme::label(c, fonts::small(), theme::muted(),
                     t("Управляется тумблерами на корпусе.", "Controlled by the switches on the case."));
    }
    app::onRefresh(c, refreshPrivacy);
}

// --- Калибровка касания -------------------------------------------------------------
// Касание промахивается — откалибровать заново. Калибровка идёт при
// включении (до запуска интерфейса), поэтому: отметка + перезагрузка.
static void restartTimerCb(lv_timer_t*) { restart::now(); }

static void calibrateCb(lv_event_t* e) {
    display::requestCalibration();
    lv_obj_t* btn = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_label_set_text(lv_obj_get_child(btn, 0), t("Перезагружаюсь...", "Restarting..."));
    Serial.println("Экран: калибровка касания после перезагрузки");
    lv_timer_t* tm = lv_timer_create(restartTimerCb, 700, nullptr);  // успеть нарисовать
    lv_timer_set_repeat_count(tm, 1);
}

static void openTouchCal() {
    lv_obj_t* c = app::openPanel(t("Калибровка касания", "Touch calibration"));
    if (c == nullptr) return;
    lv_obj_t* l = theme::label(c, fonts::small(), theme::text(),
                               t("Если касание попадает мимо кнопок — откалибруй экран. Часы "
                                 "перезагрузятся, на экране появятся стрелки в углах: коснись "
                                 "каждого угла по очереди (лучше стилусом или ногтем).",
                                 "If touches miss the buttons, calibrate the screen. The clock "
                                 "restarts and shows arrows in the corners: touch each corner in "
                                 "turn (a stylus or fingernail works best)."));
    lv_obj_set_width(l, 440);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_t* b = theme::button(c, t("Перезагрузить и откалибровать", "Restart and calibrate"), calibrateCb);
    lv_obj_set_width(b, 440);
}

// --- Об устройстве ------------------------------------------------------------------
static lv_obj_t* s_about = nullptr;

static void refreshAbout() {
    const state::Snapshot s = state::get();
    // Уход DS3231 меряется по времени из интернета, раз в неделю.
    char drift[64];
    if (!s.hasRtc) {
        snprintf(drift, sizeof(drift), "%s", t("нет", "none"));
    } else if (isnan(s.rtcDriftSPerDay)) {
        snprintf(drift, sizeof(drift), "%s", t("уход ещё меряется (неделя)", "drift is being measured (a week)"));
    } else {
        snprintf(drift, sizeof(drift), t("уход %+.2f с/сутки%s", "drift %+.2f s/day%s"), s.rtcDriftSPerDay,
                 s.rtcDriftRough ? t(" (грубо)", " (rough)") : "");
    }
    lv_label_set_text_fmt(
        s_about,
        t("Веб-страница:  http://%s  (aegisdesk.local)\n"
          "Wi‑Fi:  %s, %d дБм\n"
          "Питание:  %s\n"
          "Работает:  %lu ч %lu мин\n"
          "Память:  SRAM %lu КБ, PSRAM %lu КБ свободно\n"
          "Тумблеры и энкодер %s, камера %s, микрофон %s\n"
          "Часы DS3231:  %s\n"
          "Запросы к CoinMarketCap:  %lu за сутки, %lu за месяц\n"
          "Telegram:  %s, не принято сообщений %lu",
          "Web page:  http://%s  (aegisdesk.local)\n"
          "Wi‑Fi:  %s, %d dBm\n"
          "Power:  %s\n"
          "Uptime:  %lu h %lu min\n"
          "Memory:  SRAM %lu KB, PSRAM %lu KB free\n"
          "Switches and encoder %s, camera %s, microphone %s\n"
          "DS3231 clock:  %s\n"
          "CoinMarketCap requests:  %lu today, %lu this month\n"
          "Telegram:  %s, messages refused %lu"),
        s.ip[0] ? s.ip : "—", s.wifiConnected ? WiFi.SSID().c_str() : t("нет", "none"), s.wifiRssi,
        s.usbPower ? "USB" : t("аккумулятор", "battery"),
        (unsigned long)(millis() / 3600000UL), (unsigned long)(millis() / 60000UL % 60),
        (unsigned long)(ESP.getFreeHeap() / 1024), (unsigned long)(ESP.getFreePsram() / 1024),
        s.hasExpander ? t("есть", "present") : t("нет (всё с экрана)", "none (touch only)"), s.camSwitchOn ? t("вкл", "on") : t("выкл", "off"),
        s.micSwitchOn ? t("вкл", "on") : t("выкл", "off"), drift, (unsigned long)s.cmcDay, (unsigned long)s.cmcMonth,
        s.tgTokenBad ? t("неверный токен", "wrong token") : t("ошибок токена нет", "token is fine"),
        (unsigned long)s.tgDropped);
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

// --- Тревоги: пороги, тихие часы, «нет дома» ----------------------------------------
// Те же настройки, что в вебе: co2warn, pmwarn, radmin, quiet, away.
// Пороги применяются сразу после «Сохранить» (core/sensor_task).
struct ThresholdRow {
    lv_obj_t* slider;
    lv_obj_t* label;
    const char* ru;  // «CO₂: тревога выше %d ppm»
    const char* en;
};
static ThresholdRow s_co2Row, s_pmRow, s_radRow;
static lv_obj_t* s_quietFrom = nullptr;
static lv_obj_t* s_quietTo = nullptr;
static lv_obj_t* s_awaySw = nullptr;

static void thresholdLabelCb(lv_event_t* e) {
    const ThresholdRow* r = static_cast<const ThresholdRow*>(lv_event_get_user_data(e));
    lv_label_set_text_fmt(r->label, t(r->ru, r->en), (int)lv_slider_get_value(r->slider));
}

static void thresholdRow(lv_obj_t* c, ThresholdRow& r, int lo, int hi, int value, const char* ru, const char* en) {
    r.ru = ru;
    r.en = en;
    r.label = theme::label(c, fonts::small(), theme::muted(), "");
    r.slider = slider(c, lo, hi, value);
    lv_obj_add_event_cb(r.slider, thresholdLabelCb, LV_EVENT_VALUE_CHANGED, &r);
    lv_label_set_text_fmt(r.label, t(ru, en), value);
}

static int settingInt(const String& v, int def) {
    const int x = v.toInt();
    return x > 0 ? x : def;
}

static void alertsSaveCb(lv_event_t*) {
    char buf[16];
    // Значения по умолчанию храним пустыми: потом их можно поменять в прошивке.
    const int co2 = lv_slider_get_value(s_co2Row.slider);
    const int pm = lv_slider_get_value(s_pmRow.slider);
    const int rad = lv_slider_get_value(s_radRow.slider);
    snprintf(buf, sizeof(buf), "%d", co2);
    settings::set("co2warn", co2 == 1200 ? "" : buf);
    snprintf(buf, sizeof(buf), "%d", pm);
    settings::set("pmwarn", pm == 35 ? "" : buf);
    snprintf(buf, sizeof(buf), "%d", rad);
    settings::set("radmin", rad == 30 ? "" : buf);
    const int from = lv_roller_get_selected(s_quietFrom);
    const int to = lv_roller_get_selected(s_quietTo);
    snprintf(buf, sizeof(buf), "%d-%d", from, to);
    settings::set("quiet", from == to ? "" : buf);
    settings::set("away", lv_obj_has_state(s_awaySw, LV_STATE_CHECKED) ? "1" : "");
    app::toast(t("Сохранено", "Saved"));
    app::closePanel();
}

static void openAlerts() {
    lv_obj_t* c = app::openPanel(t("Тревоги", "Alerts"));
    if (c == nullptr) return;
    const settings::Config cfg = settings::get();
    thresholdRow(c, s_co2Row, 600, 3000, settingInt(cfg.co2Warn, 1200),
                 "CO₂: тревога выше %d ppm (обычно 1200)", "CO₂: alert above %d ppm (default 1200)");
    thresholdRow(c, s_pmRow, 5, 150, settingInt(cfg.pmWarn, 35),
                 "Пыль PM2.5: тревога выше %d мкг/м³ (обычно 35)", "Dust PM2.5: alert above %d µg/m³ (default 35)");
    thresholdRow(c, s_radRow, 15, 100, settingInt(cfg.radMin, 30),
                 "Радиация: порог не ниже %d мкР/ч (обычно 30)", "Radiation: threshold at least %d µR/h (default 30)");
    lv_obj_t* hint = theme::label(c, fonts::small(), theme::muted(),
                                  t("Порог радиации растёт сам, если твой фон выше: тревога при двойном фоне.",
                                    "The radiation threshold rises by itself if your background is higher: "
                                    "the alert fires at twice the background."));
    lv_obj_set_width(hint, 440);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);

    theme::label(c, fonts::small(), theme::muted(),
                 t("Тихие часы бота: CO₂ и пыль ночью не шлёт (одинаковые — выкл)",
                   "Bot quiet hours: no CO₂ and dust at night (same = off)"));
    lv_obj_t* row = theme::box(c, 440, 84);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 16, 0);
    int from = 0, to = 0;
    if (sscanf(cfg.quiet.c_str(), "%d-%d", &from, &to) != 2) { from = 0; to = 0; }
    s_quietFrom = hourRoller(row, from);
    theme::label(row, fonts::large(), theme::muted(), "→");
    s_quietTo = hourRoller(row, to);

    lv_obj_t* card = theme::cardBox(c, 456, 76);
    lv_obj_t* l = theme::label(card, fonts::normal(), theme::text(), t("Нет дома", "Away"));
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t* h = theme::label(card, fonts::small(), theme::muted(),
                               t("все тревоги сразу, снимок, «кто-то пришёл»", "all alerts, photo, \"someone came in\""));
    lv_obj_align(h, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    s_awaySw = lv_switch_create(card);
    lv_obj_set_size(s_awaySw, 64, 34);
    lv_obj_set_style_bg_color(s_awaySw, theme::accent(),
                              static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    lv_obj_align(s_awaySw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (cfg.away == "1") lv_obj_add_state(s_awaySw, LV_STATE_CHECKED);

    lv_obj_t* save = theme::button(c, t("Сохранить", "Save"), alertsSaveCb);
    lv_obj_set_width(save, 440);
}

// --- Обновление прошивки с GitHub --------------------------------------------------
// Первое нажатие — проверка, второе (если есть новая) — установка.
static lv_obj_t* s_otaStatus = nullptr;
static lv_obj_t* s_otaButton = nullptr;

static void refreshOta() {
    const state::Snapshot s = state::get();
    lv_label_set_text(s_otaStatus, s.otaStatus[0] ? s.otaStatus : "");
    const char* text = ota_github::busy()              ? t("Подожди...", "Please wait...")
                       : ota_github::updateAvailable() ? t("Установить", "Install")
                                                       : t("Проверить обновление", "Check for update");
    lv_label_set_text(lv_obj_get_child(s_otaButton, 0), text);
}

static void otaCb(lv_event_t*) {
    if (ota_github::busy()) return;
    if (ota_github::updateAvailable()) {
        ota_github::install();
    } else {
        ota_github::check();
    }
    refreshOta();
}

static void openOta() {
    lv_obj_t* c = app::openPanel(t("Обновление прошивки", "Firmware update"));
    if (c == nullptr) return;
    char v[64];
    snprintf(v, sizeof(v), t("Установлена: %s", "Installed: %s"), AEGIS_VERSION);
    theme::label(c, fonts::normal(), theme::text(), v);
    lv_obj_t* l = theme::label(c, fonts::small(), theme::muted(),
                               t("Новая версия берётся из релизов проекта на GitHub. Запись около "
                                 "минуты, потом перезагрузка. Сбой — останется старая прошивка.",
                                 "The new version comes from the project's GitHub releases. Writing "
                                 "takes about a minute, then a restart. On failure the old firmware stays."));
    lv_obj_set_width(l, 440);
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_WRAP);
    s_otaButton = theme::button(c, t("Проверить обновление", "Check for update"), otaCb);
    lv_obj_set_width(s_otaButton, 440);
    s_otaStatus = theme::label(c, fonts::small(), theme::text(), "");
    lv_obj_set_width(s_otaStatus, 440);
    lv_label_set_long_mode(s_otaStatus, LV_LABEL_LONG_MODE_WRAP);
    app::onRefresh(c, refreshOta);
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
    {LV_SYMBOL_EYE_OPEN, "Камера и микрофон", "Camera, microphone", openPrivacy},
    {LV_SYMBOL_EDIT, "Калибровка касания", "Touch calibration", openTouchCal},
    {LV_SYMBOL_WARNING, "Тревоги", "Alerts", openAlerts},
    {LV_SYMBOL_DOWNLOAD, "Обновление", "Firmware update", openOta},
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
