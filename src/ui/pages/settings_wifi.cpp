// =============================================================================
//  Окно Wi‑Fi: поиск сетей, выбор, пароль экранной клавиатурой
// =============================================================================
//  «Искать сети» запускает поиск в фоне (2–4 с, экран не замирает), список
//  появляется сам. Нажал на сеть — окно пароля с клавиатурой; для открытой
//  сети подключение сразу. «Ввести имя вручную» — для скрытой сети.
//  Имя и пароль сохраняются в настройки ssid/pass, задача сети подключается
//  к новой сети сама (как после set ssid в мониторе порта).
// =============================================================================

#include <Arduino.h>
#include <WiFi.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr int MAX_NETS = 12;

static struct {
    lv_obj_t* status;
    lv_obj_t* list;
    bool scanning;
    char ssids[MAX_NETS][33];
    bool open[MAX_NETS];
    lv_obj_t* ssidArea;  // в окне пароля
    lv_obj_t* passArea;
} WF;

static void connectTo(const char* ssid, const char* pass) {
    settings::set("ssid", ssid);
    settings::set("pass", pass);
    Serial.printf("Экран: Wi‑Fi → %s\n", ssid);  // пароль в лог не пишем
}

// --- Окно пароля --------------------------------------------------------------------
static void passConnectCb(lv_event_t*) {
    const char* ssid = lv_textarea_get_text(WF.ssidArea);
    if (ssid[0] == '\0') return;
    connectTo(ssid, lv_textarea_get_text(WF.passArea));
    app::closePanel();  // окно пароля
    lv_label_set_text(WF.status, t("Подключаюсь...", "Connecting..."));
}

static void showPassCb(lv_event_t* e) {
    lv_obj_t* sw = static_cast<lv_obj_t*>(lv_event_get_target(e));
    lv_textarea_set_password_mode(WF.passArea, !lv_obj_has_state(sw, LV_STATE_CHECKED));
}

// Нажатие на поле — клавиатура пишет в него.
static void areaFocusCb(lv_event_t* e) {
    lv_obj_t* kb = static_cast<lv_obj_t*>(lv_event_get_user_data(e));
    lv_keyboard_set_textarea(kb, static_cast<lv_obj_t*>(lv_event_get_target(e)));
}

static lv_obj_t* textArea(lv_obj_t* parent, const char* placeholder) {
    lv_obj_t* ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_placeholder_text(ta, placeholder);
    lv_obj_set_width(ta, 330);
    lv_obj_set_style_text_font(ta, fonts::small(), 0);
    lv_obj_set_style_bg_color(ta, theme::card(), 0);
    lv_obj_set_style_border_color(ta, theme::accent(), LV_STATE_FOCUSED);
    return ta;
}

static void openPassword(const char* ssid) {
    lv_obj_t* c = app::openPanel(t("Пароль сети", "Network password"));
    if (c == nullptr) return;
    // Окно без прокрутки: поля сверху, клавиатура снизу во всю ширину.
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_gap(c, 6, 0);
    WF.ssidArea = textArea(c, t("Имя сети", "Network name"));
    lv_textarea_set_text(WF.ssidArea, ssid);
    lv_obj_t* go = theme::button(c, t("Подключить", "Connect"), passConnectCb);
    lv_obj_set_width(go, 112);
    WF.passArea = textArea(c, t("Пароль", "Password"));
    lv_textarea_set_password_mode(WF.passArea, true);
    lv_obj_t* show = lv_switch_create(c);
    lv_obj_set_style_bg_color(show, theme::accent(), static_cast<lv_style_selector_t>(LV_PART_INDICATOR) | LV_STATE_CHECKED);
    lv_obj_add_event_cb(show, showPassCb, LV_EVENT_VALUE_CHANGED, nullptr);
    theme::label(c, fonts::small(), theme::muted(), t("показать", "show"));

    lv_obj_t* kb = lv_keyboard_create(lv_obj_get_parent(c));
    lv_obj_set_size(kb, 480, 150);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(kb, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(kb, theme::bg(), 0);
    lv_obj_set_style_bg_color(kb, theme::cardHi(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, theme::text(), LV_PART_ITEMS);
    lv_obj_add_event_cb(WF.ssidArea, areaFocusCb, LV_EVENT_FOCUSED, kb);
    lv_obj_add_event_cb(WF.passArea, areaFocusCb, LV_EVENT_FOCUSED, kb);
    lv_obj_add_event_cb(kb, passConnectCb, LV_EVENT_READY, nullptr);  // клавиша ✓
    // Имя уже выбрано — сразу печатаем пароль, иначе имя.
    lv_obj_t* first = ssid[0] ? WF.passArea : WF.ssidArea;
    lv_keyboard_set_textarea(kb, first);
    lv_obj_add_state(first, LV_STATE_FOCUSED);
}

// --- Список сетей -------------------------------------------------------------------
static void netCb(lv_event_t* e) {
    const int i = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    if (WF.open[i]) {
        connectTo(WF.ssids[i], "");
        lv_label_set_text(WF.status, t("Подключаюсь...", "Connecting..."));
    } else {
        openPassword(WF.ssids[i]);
    }
}

static void manualCb(lv_event_t*) { openPassword(""); }

static void scanCb(lv_event_t*) {
    if (WF.scanning) return;
    lv_obj_clean(WF.list);
    // true — в фоне: результат заберёт refreshWifi, когда будет готов.
    WiFi.scanNetworks(true, false);
    WF.scanning = true;
}

static void fillList(int n) {
    lv_obj_clean(WF.list);
    int shown = 0;
    for (int i = 0; i < n && shown < MAX_NETS; ++i) {
        const String ssid = WiFi.SSID(i);
        if (ssid.length() == 0) continue;  // скрытая сеть: только вручную
        bool dup = false;                  // одна сеть с нескольких точек — показать раз
        for (int k = 0; k < shown; ++k) dup |= ssid == WF.ssids[k];
        if (dup) continue;
        snprintf(WF.ssids[shown], sizeof(WF.ssids[shown]), "%s", ssid.c_str());
        WF.open[shown] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
        const int rssi = WiFi.RSSI(i);
        char text[64];
        // Значок замка — сеть с паролем. Сигнал в дБм: -50 отлично, -80 плохо.
        snprintf(text, sizeof(text), "%s%s   %d dBm", WF.open[shown] ? "" : LV_SYMBOL_EYE_CLOSE " ",
                 WF.ssids[shown], rssi);
        lv_obj_t* b = theme::button(WF.list, text, netCb, reinterpret_cast<void*>(static_cast<intptr_t>(shown)), false);
        lv_obj_set_width(b, 440);
        lv_obj_set_style_text_align(lv_obj_get_child(b, 0), LV_TEXT_ALIGN_LEFT, 0);
        lv_obj_align(lv_obj_get_child(b, 0), LV_ALIGN_LEFT_MID, 0, 0);
        ++shown;
    }
    if (shown == 0) {
        theme::label(WF.list, fonts::small(), theme::muted(), t("Сетей не найдено", "No networks found"));
    }
}

static void refreshWifi() {
    if (WF.scanning) {
        const int n = WiFi.scanComplete();  // -1 — ещё ищет, -2 — ошибка
        if (n == WIFI_SCAN_RUNNING) {
            lv_label_set_text(WF.status, t("Ищу сети...", "Scanning..."));
            return;
        }
        WF.scanning = false;
        fillList(n > 0 ? n : 0);
        WiFi.scanDelete();
    }
    const state::Snapshot s = state::get();
    if (s.wifiConnected) {
        lv_label_set_text_fmt(WF.status, t("Подключено: %s, %s", "Connected: %s, %s"),
                              WiFi.SSID().c_str(), s.ip);
        lv_obj_set_style_text_color(WF.status, theme::good(), 0);
    } else {
        lv_label_set_text(WF.status, s.wifiConfigured ? t("Нет подключения", "Not connected")
                                                      : t("Сеть не выбрана", "No network chosen"));
        lv_obj_set_style_text_color(WF.status, theme::warn(), 0);
    }
}

void openWifi() {
    lv_obj_t* c = app::openPanel("Wi‑Fi");
    if (c == nullptr) return;
    WF.scanning = false;
    WF.status = theme::label(c, fonts::small(), theme::muted(), "");
    lv_obj_t* row = theme::box(c, 456, 48);
    lv_obj_t* scan = theme::button(row, t("Искать сети", "Scan"), scanCb);
    lv_obj_align(scan, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t* manual = theme::button(row, t("Ввести имя вручную", "Enter name"), manualCb, nullptr, false);
    lv_obj_align(manual, LV_ALIGN_RIGHT_MID, 0, 0);
    WF.list = theme::box(c, 456, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(WF.list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(WF.list, 6, 0);
    app::onRefresh(c, refreshWifi);
    scanCb(nullptr);  // сразу искать
}

}  // namespace pages
