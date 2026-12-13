// =============================================================================
//  Таймер: обратный отсчёт для кухни, проветривания, работы
// =============================================================================
//  Кнопки 1, 3, 5, 10, 15, 25 мин ставят время, «+1 мин» добавляет минуту
//  (и во время отсчёта). «Старт» / «Пауза», «Сброс».
//  Время вышло: на весь экран «Время вышло!» и играет радио (последняя
//  станция). Коснись экрана — радио замолчит.
//  Отсчёт идёт по millis(), а не по таймеру LVGL: пролистал на другую
//  страницу — таймер всё равно идёт и сработает.
// =============================================================================

#include <Arduino.h>

#include "core/i18n.h"
#include "services/audio.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/lvgl_port.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

// Состояние таймера живёт вне страницы: пересборка интерфейса (смена языка)
// его не сбрасывает.
static uint32_t s_setS = 5 * 60;     // выбранное время
static uint32_t s_leftS = 5 * 60;    // осталось (на паузе)
static uint32_t s_endMs = 0;         // когда кончится (идёт)
static bool s_running = false;

static struct {
    lv_obj_t* time;
    lv_obj_t* bar;
    lv_obj_t* startBtn;
    lv_obj_t* overlay;
} TMR;

static uint32_t leftNow() {
    if (!s_running) return s_leftS;
    const int32_t ms = static_cast<int32_t>(s_endMs - millis());
    return ms > 0 ? (static_cast<uint32_t>(ms) + 999) / 1000 : 0;
}

static void overlayCb(lv_event_t*) {
    audio::radioStop();
    lv_obj_delete_async(TMR.overlay);  // мы внутри события этого объекта
    TMR.overlay = nullptr;
}

static void finished() {
    s_running = false;
    s_leftS = s_setS;
    Serial.println("Таймер: время вышло");
    audio::radioPlay(-1);
    lvgl_port::poke();  // разбудить притушенный экран
    lv_obj_t* o = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, 480, 320);
    lv_obj_set_style_bg_color(o, theme::bg(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_clickable(o, true);
    lv_obj_add_event_cb(o, overlayCb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t* l = theme::label(o, fonts::large(), theme::warn(), t("Время вышло!", "Time is up!"));
    lv_obj_align(l, LV_ALIGN_CENTER, 0, -20);
    lv_obj_t* h = theme::label(o, fonts::normal(), theme::accent(),
                               t("Коснись экрана, чтобы выключить", "Touch the screen to stop"));
    lv_obj_align(h, LV_ALIGN_BOTTOM_MID, 0, -40);
    TMR.overlay = o;
}

static void refreshTimer() {
    if (s_running && leftNow() == 0) finished();
    const uint32_t left = leftNow();
    if (left >= 3600) {
        lv_label_set_text_fmt(TMR.time, "%lu:%02lu:%02lu", (unsigned long)(left / 3600),
                              (unsigned long)(left / 60 % 60), (unsigned long)(left % 60));
    } else {
        lv_label_set_text_fmt(TMR.time, "%02lu:%02lu", (unsigned long)(left / 60), (unsigned long)(left % 60));
    }
    lv_obj_set_style_text_color(TMR.time, s_running ? theme::text() : theme::muted(), 0);
    lv_bar_set_value(TMR.bar, s_setS ? static_cast<int32_t>(left * 1000 / s_setS) : 0, LV_ANIM_OFF);
    lv_label_set_text(lv_obj_get_child(TMR.startBtn, 0),
                      s_running ? t(LV_SYMBOL_PAUSE "  Пауза", LV_SYMBOL_PAUSE "  Pause")
                                : t(LV_SYMBOL_PLAY "  Старт", LV_SYMBOL_PLAY "  Start"));
}

static void presetCb(lv_event_t* e) {
    s_setS = static_cast<uint32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))) * 60;
    s_leftS = s_setS;
    s_running = false;
    refreshTimer();
}

static void plusCb(lv_event_t*) {
    s_setS += 60;
    if (s_running) s_endMs += 60000;
    else s_leftS += 60;
    refreshTimer();
}

static void startCb(lv_event_t*) {
    if (s_running) {
        s_leftS = leftNow();
        s_running = false;
    } else if (s_leftS > 0) {
        s_endMs = millis() + s_leftS * 1000;
        s_running = true;
    }
    refreshTimer();
}

static void resetCb(lv_event_t*) {
    s_running = false;
    s_leftS = s_setS;
    refreshTimer();
}

void buildTimer(lv_obj_t* tile) {
    TMR.overlay = nullptr;
    TMR.time = theme::label(tile, fonts::huge(), theme::text(), "");
    lv_obj_align(TMR.time, LV_ALIGN_TOP_MID, 0, 4);

    TMR.bar = lv_bar_create(tile);
    lv_obj_set_size(TMR.bar, 440, 8);
    lv_bar_set_range(TMR.bar, 0, 1000);
    lv_obj_set_style_bg_color(TMR.bar, theme::cardHi(), 0);
    lv_obj_set_style_bg_color(TMR.bar, theme::accent(), LV_PART_INDICATOR);
    lv_obj_align(TMR.bar, LV_ALIGN_TOP_MID, 0, 104);

    lv_obj_t* presets = theme::box(tile, 456, 48);
    lv_obj_align(presets, LV_ALIGN_TOP_MID, 0, 124);
    lv_obj_set_flex_flow(presets, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(presets, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    static const int MINUTES[] = {1, 3, 5, 10, 15, 25};
    for (int m : MINUTES) {
        char text[12];
        snprintf(text, sizeof(text), "%d", m);
        lv_obj_t* b = theme::button(presets, text, presetCb, reinterpret_cast<void*>(static_cast<intptr_t>(m)), false);
        lv_obj_set_width(b, 64);
    }

    lv_obj_t* row = theme::box(tile, 456, 52);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 184);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* plus = theme::button(row, t("+1 мин", "+1 min"), plusCb, nullptr, false);
    lv_obj_set_width(plus, 120);
    TMR.startBtn = theme::button(row, "", startCb);
    lv_obj_set_width(TMR.startBtn, 170);
    lv_obj_t* reset = theme::button(row, t("Сброс", "Reset"), resetCb, nullptr, false);
    lv_obj_set_width(reset, 120);

    app::onRefresh(tile, refreshTimer);
}

}  // namespace pages
