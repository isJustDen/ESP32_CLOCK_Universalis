// =============================================================================
//  Графики: CO₂, PM2.5, температура, влажность за сутки или неделю
// =============================================================================
//  Кнопки сверху выбирают показатель и период. График — линия из 96 точек
//  (сутки: по 15 минут, неделя: по 1 ч 45 мин). Тусклыми линиями — пороги
//  «так себе» и «плохо» (для CO₂ и PM2.5). Внизу минимум, максимум и
//  последнее значение. Данные — та же история, что на веб-странице /history
//  (точка раз в 5 минут, нужно точное время).
//  Перерисовывается раз в минуту или сразу после нажатия кнопки.
// =============================================================================

#include <Arduino.h>
#include <math.h>

#include "core/i18n.h"
#include "services/history_log.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr size_t POINTS = 96;

struct ChartMetric {
    history::Metric metric;
    const char* ru;
    const char* en;
    const char* unitRu;
    const char* unitEn;
    float warn;      // порог «так себе», NAN — нет
    float bad;       // порог «плохо»
    int decimals;
    uint32_t color;
};
static const ChartMetric METRICS[] = {
    {history::Co2, "CO₂", "CO₂", "ppm", "ppm", 800, 1200, 0, 0x2EC4B6},
    {history::Pm25, "PM2.5", "PM2.5", "мкг/м³", "µg/m³", 15, 35, 1, 0xFFB020},
    {history::Temp, "Темп.", "Temp", "°C", "°C", NAN, NAN, 1, 0xFF7A7A},
    {history::Humidity, "Влажн.", "Humid.", "%", "%", NAN, NAN, 0, 0x6CB8FF},
};
static constexpr int METRIC_COUNT = sizeof(METRICS) / sizeof(METRICS[0]);

static struct {
    lv_obj_t* chart;
    lv_chart_series_t* ser;
    lv_chart_series_t* warnSer;
    lv_chart_series_t* badSer;
    lv_obj_t* metricBtn[METRIC_COUNT];
    lv_obj_t* periodBtn[2];
    lv_obj_t* stats;
    lv_obj_t* empty;
    int metric;
    int period;          // 0 — сутки, 1 — неделя
    uint32_t drawnMs;
    bool dirty;
} C;

static void styleToggle(lv_obj_t* b, bool on) {
    lv_obj_set_style_bg_color(b, on ? theme::accent() : theme::cardHi(), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), on ? lv_color_hex(0x06201D) : theme::text(), 0);
}

static void redraw() {
    const ChartMetric& m = METRICS[C.metric];
    for (int i = 0; i < METRIC_COUNT; ++i) styleToggle(C.metricBtn[i], i == C.metric);
    for (int i = 0; i < 2; ++i) styleToggle(C.periodBtn[i], i == C.period);

    static float values[POINTS];
    const size_t filled = history_log::series(m.metric, C.period == 0 ? 24 : 168, values, POINTS);
    lv_obj_set_hidden(C.empty, filled > 0);

    // Масштаб: целые для графика (у десятичных показателей — x10).
    const float k = m.decimals > 0 ? 10.0f : 1.0f;
    float lo = INFINITY, hi = -INFINITY, last = NAN;
    for (size_t i = 0; i < POINTS; ++i) {
        if (isnan(values[i])) continue;
        lo = fminf(lo, values[i]);
        hi = fmaxf(hi, values[i]);
        last = values[i];
    }
    if (filled == 0) { lo = 0; hi = 1; }
    // Пороги видны, если они рядом с данными.
    const bool showWarn = !isnan(m.warn) && m.warn < hi * 1.3f;
    const bool showBad = !isnan(m.bad) && m.bad < hi * 1.3f;
    float top = hi, bottom = lo;
    if (showWarn) top = fmaxf(top, m.warn);
    if (showBad) top = fmaxf(top, m.bad);
    const float pad = fmaxf((top - bottom) * 0.1f, m.decimals > 0 ? 0.5f : 5.0f);
    lv_chart_set_axis_range(C.chart, LV_CHART_AXIS_PRIMARY_Y, (int32_t)floorf((bottom - pad) * k),
                            (int32_t)ceilf((top + pad) * k));

    lv_chart_set_series_color(C.chart, C.ser, lv_color_hex(m.color));
    for (size_t i = 0; i < POINTS; ++i) {
        lv_chart_set_series_value_by_id(C.chart, C.ser, i,
                                        isnan(values[i]) ? LV_CHART_POINT_NONE : (int32_t)lroundf(values[i] * k));
        lv_chart_set_series_value_by_id(C.chart, C.warnSer, i,
                                        showWarn ? (int32_t)lroundf(m.warn * k) : LV_CHART_POINT_NONE);
        lv_chart_set_series_value_by_id(C.chart, C.badSer, i,
                                        showBad ? (int32_t)lroundf(m.bad * k) : LV_CHART_POINT_NONE);
    }
    lv_chart_refresh(C.chart);

    const char* unit = t(m.unitRu, m.unitEn);
    if (filled > 0) {
        lv_label_set_text_fmt(C.stats, t("мин %.*f   макс %.*f   сейчас %.*f %s",
                                         "min %.*f   max %.*f   now %.*f %s"),
                              m.decimals, lo, m.decimals, hi, m.decimals, last, unit);
    } else {
        lv_label_set_text(C.stats, "");
    }
    C.drawnMs = millis();
    C.dirty = false;
}

static void refreshCharts() {
    if (C.dirty || millis() - C.drawnMs >= 60000) redraw();
}

static void metricCb(lv_event_t* e) {
    C.metric = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    C.dirty = true;
    refreshCharts();
}

static void periodCb(lv_event_t* e) {
    C.period = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
    C.dirty = true;
    refreshCharts();
}

static lv_obj_t* toggle(lv_obj_t* parent, const char* text, lv_event_cb_t cb, int value) {
    lv_obj_t* b = theme::button(parent, text, cb, reinterpret_cast<void*>(static_cast<intptr_t>(value)), false);
    lv_obj_set_style_pad_hor(b, 10, 0);
    lv_obj_set_style_min_height(b, 38, 0);
    lv_obj_set_height(b, 38);
    return b;
}

void buildCharts(lv_obj_t* tile) {
    lv_obj_t* row = theme::box(tile, 456, 40);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 5, 0);
    for (int i = 0; i < METRIC_COUNT; ++i) {
        C.metricBtn[i] = toggle(row, t(METRICS[i].ru, METRICS[i].en), metricCb, i);
    }
    lv_obj_t* spacer = theme::box(row, 1, 1);
    lv_obj_set_flex_grow(spacer, 1);
    C.periodBtn[0] = toggle(row, t("24ч", "24h"), periodCb, 0);
    C.periodBtn[1] = toggle(row, t("7д", "7d"), periodCb, 1);

    lv_obj_t* card = theme::cardBox(tile, 456, 184);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 48);
    lv_obj_set_style_pad_all(card, 6, 0);
    C.chart = lv_chart_create(card);
    lv_obj_set_size(C.chart, 444, 172);
    lv_obj_center(C.chart);
    lv_chart_set_type(C.chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(C.chart, POINTS);
    lv_chart_set_div_line_count(C.chart, 4, 0);
    lv_obj_set_style_bg_opa(C.chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(C.chart, 0, 0);
    lv_obj_set_style_line_color(C.chart, theme::cardHi(), LV_PART_MAIN);
    lv_obj_set_style_size(C.chart, 0, 0, LV_PART_INDICATOR);  // без точек, только линия
    lv_obj_set_style_line_width(C.chart, 3, LV_PART_ITEMS);
    lv_obj_set_clickable(C.chart, false);  // не мешать листать страницы
    C.warnSer = lv_chart_add_series(C.chart, lv_color_hex(0x6B5520), LV_CHART_AXIS_PRIMARY_Y);
    C.badSer = lv_chart_add_series(C.chart, lv_color_hex(0x6B2A2B), LV_CHART_AXIS_PRIMARY_Y);
    C.ser = lv_chart_add_series(C.chart, theme::accent(), LV_CHART_AXIS_PRIMARY_Y);

    C.empty = theme::label(card, fonts::small(), theme::muted(),
                           t("Истории пока нет: точка раз в 5 минут, нужно точное время",
                             "No history yet: one point per 5 minutes, needs the correct time"));
    lv_obj_set_width(C.empty, 400);
    lv_label_set_long_mode(C.empty, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(C.empty, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(C.empty);

    C.stats = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_align(C.stats, LV_ALIGN_BOTTOM_LEFT, 14, -8);

    C.dirty = true;
    app::onRefresh(tile, refreshCharts);
}

}  // namespace pages
