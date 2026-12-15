// =============================================================================
//  Таймер и секундомер: отсчёт для кухни, проветривания, работы
// =============================================================================
//  Внизу кнопка переключает режим.
//  Таймер: кнопки 1, 3, 5, 10, 15, 25 мин ставят время, «+1 мин» добавляет
//  минуту (и во время отсчёта). «Старт» / «Пауза», «Сброс».
//  Время вышло: на весь экран «Время вышло!» и сигнал «пи-пи-пи» каждые
//  4 с (до 2 минут, без интернета). Коснись экрана — тишина.
//  Секундомер: десятые доли секунды, «Круг» запоминает до 3 последних кругов.
//  Отсчёт идёт по millis(), а не по таймеру LVGL: пролистал на другую
//  страницу — таймер и секундомер всё равно идут.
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

// Секундомер.
static bool s_swMode = false;        // на странице секундомер, а не таймер
static bool s_swRunning = false;
static uint32_t s_swStartMs = 0;     // millis() последнего «Старт»
static uint32_t s_swAccumMs = 0;     // накоплено до последней паузы
static uint32_t s_laps[3] = {};      // последние круги, [0] — самый новый
static int s_lapCount = 0;

static struct {
    lv_obj_t* time;
    lv_obj_t* bar;
    lv_obj_t* presets;
    lv_obj_t* laps;
    lv_obj_t* plusBtn;
    lv_obj_t* startBtn;
    lv_obj_t* modeBtn;
    lv_obj_t* overlay;
    lv_timer_t* fast;                // 10 раз в секунду, пока виден секундомер
} TMR;

static uint32_t swNowMs() {
    return s_swAccumMs + (s_swRunning ? millis() - s_swStartMs : 0);
}

static void formatSw(char* out, size_t size, uint32_t ms) {
    const uint32_t s = ms / 1000;
    if (s >= 3600) {
        snprintf(out, size, "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
                 (unsigned long)(s % 60));
    } else {
        snprintf(out, size, "%02lu:%02lu.%lu", (unsigned long)(s / 60), (unsigned long)(s % 60),
                 (unsigned long)(ms / 100 % 10));
    }
}

static void refreshStopwatch() {
    char buf[24];
    formatSw(buf, sizeof(buf), swNowMs());
    lv_label_set_text(TMR.time, buf);
    lv_obj_set_style_text_color(TMR.time, s_swRunning ? theme::text() : theme::muted(), 0);
}

static void fastTick(lv_timer_t*) {
    if (s_swMode) refreshStopwatch();
}

static uint32_t leftNow() {
    if (!s_running) return s_leftS;
    const int32_t ms = static_cast<int32_t>(s_endMs - millis());
    return ms > 0 ? (static_cast<uint32_t>(ms) + 999) / 1000 : 0;
}

static uint32_t s_ringStartMs = 0;  // когда «Время вышло!» появилось
static uint32_t s_lastBeepMs = 0;

static void overlayCb(lv_event_t*) {
    lv_obj_delete_async(TMR.overlay);  // мы внутри события этого объекта
    TMR.overlay = nullptr;
}

static void finished() {
    s_running = false;
    s_leftS = s_setS;
    Serial.println("Таймер: время вышло");
    audio::beep();
    s_ringStartMs = s_lastBeepMs = millis();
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
    // Пока не коснулись — «пи-пи-пи» каждые 4 с, но не дольше 2 минут.
    const uint32_t nowMs = millis();
    if (TMR.overlay != nullptr && nowMs - s_ringStartMs < 120000 && nowMs - s_lastBeepMs >= 4000) {
        s_lastBeepMs = nowMs;
        audio::beep();
    }
    // Подписи и видимость под режим.
    lv_obj_set_hidden(TMR.bar, s_swMode);
    lv_obj_set_hidden(TMR.presets, s_swMode);
    lv_obj_set_hidden(TMR.laps, !s_swMode);
    lv_label_set_text(lv_obj_get_child(TMR.plusBtn, 0), s_swMode ? t("Круг", "Lap") : t("+1 мин", "+1 min"));
    lv_label_set_text(lv_obj_get_child(TMR.modeBtn, 0),
                      s_swMode ? t(LV_SYMBOL_LOOP "  Таймер", LV_SYMBOL_LOOP "  Timer")
                               : t(LV_SYMBOL_LOOP "  Секундомер", LV_SYMBOL_LOOP "  Stopwatch"));
    const bool running = s_swMode ? s_swRunning : s_running;
    lv_label_set_text(lv_obj_get_child(TMR.startBtn, 0),
                      running ? t(LV_SYMBOL_PAUSE "  Пауза", LV_SYMBOL_PAUSE "  Pause")
                              : t(LV_SYMBOL_PLAY "  Старт", LV_SYMBOL_PLAY "  Start"));
    if (s_swMode) {
        refreshStopwatch();
        char text[96] = "";
        size_t used = 0;
        for (int i = 0; i < s_lapCount && used < sizeof(text); ++i) {
            char lap[20];
            formatSw(lap, sizeof(lap), s_laps[i]);
            used += snprintf(text + used, sizeof(text) - used, "%s%s", i ? "    " : "", lap);
        }
        lv_label_set_text(TMR.laps, used ? text : t("«Круг» запомнит время круга", "«Lap» saves a lap time"));
        return;
    }
    const uint32_t left = leftNow();
    if (left >= 3600) {
        lv_label_set_text_fmt(TMR.time, "%lu:%02lu:%02lu", (unsigned long)(left / 3600),
                              (unsigned long)(left / 60 % 60), (unsigned long)(left % 60));
    } else {
        lv_label_set_text_fmt(TMR.time, "%02lu:%02lu", (unsigned long)(left / 60), (unsigned long)(left % 60));
    }
    lv_obj_set_style_text_color(TMR.time, s_running ? theme::text() : theme::muted(), 0);
    lv_bar_set_value(TMR.bar, s_setS ? static_cast<int32_t>(left * 1000 / s_setS) : 0, LV_ANIM_OFF);
}

static void presetCb(lv_event_t* e) {
    s_setS = static_cast<uint32_t>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))) * 60;
    s_leftS = s_setS;
    s_running = false;
    refreshTimer();
}

static void plusCb(lv_event_t*) {
    if (s_swMode) {  // «Круг»: время с прошлого круга
        static uint32_t lastLapAt = 0;
        const uint32_t now = swNowMs();
        if (s_lapCount == 0) lastLapAt = 0;
        if (now == 0) return;
        s_laps[2] = s_laps[1];
        s_laps[1] = s_laps[0];
        s_laps[0] = now - lastLapAt;
        lastLapAt = now;
        if (s_lapCount < 3) ++s_lapCount;
        refreshTimer();
        return;
    }
    s_setS += 60;
    if (s_running) s_endMs += 60000;
    else s_leftS += 60;
    refreshTimer();
}

static void startCb(lv_event_t*) {
    if (s_swMode) {
        if (s_swRunning) s_swAccumMs = swNowMs();
        else s_swStartMs = millis();
        s_swRunning = !s_swRunning;
        refreshTimer();
        return;
    }
    if (s_running) {
        s_leftS = leftNow();
        s_running = false;
    } else if (s_leftS > 0) {
        s_endMs = millis() + s_leftS * 1000;
        s_running = true;
    }
    refreshTimer();
}

static void modeCb(lv_event_t*) {
    s_swMode = !s_swMode;
    refreshTimer();
}

static void tileDeleted(lv_event_t*) {
    if (TMR.fast != nullptr) lv_timer_delete(TMR.fast);
    TMR.fast = nullptr;
}

static void resetCb(lv_event_t*) {
    if (s_swMode) {
        s_swRunning = false;
        s_swAccumMs = 0;
        s_lapCount = 0;
        refreshTimer();
        return;
    }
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

    TMR.laps = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_align(TMR.laps, LV_ALIGN_TOP_MID, 0, 138);

    lv_obj_t* presets = theme::box(tile, 456, 48);
    TMR.presets = presets;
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
    TMR.plusBtn = theme::button(row, "", plusCb, nullptr, false);
    lv_obj_set_width(TMR.plusBtn, 120);
    TMR.startBtn = theme::button(row, "", startCb);
    lv_obj_set_width(TMR.startBtn, 170);
    lv_obj_t* reset = theme::button(row, t("Сброс", "Reset"), resetCb, nullptr, false);
    lv_obj_set_width(reset, 120);

    TMR.modeBtn = theme::button(tile, "", modeCb, nullptr, false);
    lv_obj_set_size(TMR.modeBtn, 200, 34);
    lv_obj_set_style_min_height(TMR.modeBtn, 34, 0);
    lv_obj_align(TMR.modeBtn, LV_ALIGN_TOP_MID, 0, 240);

    TMR.fast = lv_timer_create(fastTick, 100, nullptr);
    lv_obj_add_event_cb(tile, tileDeleted, LV_EVENT_DELETE, nullptr);
    app::onRefresh(tile, refreshTimer);
    refreshTimer();
}

}  // namespace pages
