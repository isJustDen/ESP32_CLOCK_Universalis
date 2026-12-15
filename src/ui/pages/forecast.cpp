// =============================================================================
//  Прогноз: ближайшие сутки по 3 часа и 4 следующих дня
// =============================================================================
//  Сверху 8 столбиков: час (по времени города), температура, вероятность
//  осадков (синим, если 30% и больше). Высота полоски под температурой
//  показывает, теплее или холоднее — видно, когда потеплеет.
//  Снизу 4 дня: день недели, максимум / минимум, осадки.
//  Данные — OpenWeatherMap /forecast тем же ключом, что погода (net_task).
// =============================================================================

#include <Arduino.h>
#include <math.h>
#include <time.h>

#include "core/i18n.h"
#include "core/state.h"
#include "net_data.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static constexpr int BAR_MAX_H = 40;

static struct {
    lv_obj_t* hour[net_data::FORECAST_HOURS];
    lv_obj_t* temp[net_data::FORECAST_HOURS];
    lv_obj_t* bar[net_data::FORECAST_HOURS];
    lv_obj_t* pop[net_data::FORECAST_HOURS];
    lv_obj_t* dayName[net_data::FORECAST_DAYS];
    lv_obj_t* dayTemp[net_data::FORECAST_DAYS];
    lv_obj_t* dayPop[net_data::FORECAST_DAYS];
    lv_obj_t* empty;
} F;

static void setPop(lv_obj_t* l, int pop) {
    if (pop < 0) {
        lv_label_set_text(l, "");
        return;
    }
    lv_label_set_text_fmt(l, "%d%%", pop);
    lv_obj_set_style_text_color(l, pop >= 30 ? lv_color_hex(0x6CB8FF) : theme::muted(), 0);
}

static void refreshForecast() {
    const state::Snapshot s = state::get();
    const net_data::Forecast& f = s.forecast;
    lv_obj_set_hidden(F.empty, f.valid);
    if (!f.valid) return;

    float lo = INFINITY, hi = -INFINITY;
    for (const auto& p : f.hours) {
        if (!isnan(p.tempC)) { lo = fminf(lo, p.tempC); hi = fmaxf(hi, p.tempC); }
    }
    for (int i = 0; i < net_data::FORECAST_HOURS; ++i) {
        const net_data::ForecastPoint& p = f.hours[i];
        if (p.time == 0 || isnan(p.tempC)) {
            lv_label_set_text(F.hour[i], "");
            lv_label_set_text(F.temp[i], "");
            lv_obj_set_height(F.bar[i], 0);
            setPop(F.pop[i], -1);
            continue;
        }
        const time_t local = static_cast<time_t>(p.time + f.tzOffsetSec);
        struct tm tmv;
        gmtime_r(&local, &tmv);
        lv_label_set_text_fmt(F.hour[i], "%02d:00", tmv.tm_hour);
        lv_label_set_text_fmt(F.temp[i], "%+.0f°", p.tempC);
        const float k = hi - lo > 0.5f ? (p.tempC - lo) / (hi - lo) : 0.5f;
        lv_obj_set_height(F.bar[i], 6 + static_cast<int32_t>(k * (BAR_MAX_H - 6)));
        lv_obj_set_style_bg_color(F.bar[i], p.tempC >= 0 ? lv_color_hex(0xFF7A7A) : lv_color_hex(0x6CB8FF), 0);
        setPop(F.pop[i], p.popPct);
    }
    for (int d = 0; d < net_data::FORECAST_DAYS; ++d) {
        const net_data::ForecastDay& day = f.days[d];
        if (day.noon == 0 || isnan(day.minC)) {
            lv_label_set_text(F.dayName[d], "");
            lv_label_set_text(F.dayTemp[d], "");
            setPop(F.dayPop[d], -1);
            continue;
        }
        const time_t local = static_cast<time_t>(day.noon + f.tzOffsetSec);
        struct tm tmv;
        gmtime_r(&local, &tmv);
        if (d == 0) {
            lv_label_set_text(F.dayName[d], t("Завтра", "Tomorrow"));
        } else {
            lv_label_set_text_fmt(F.dayName[d], "%s %d", i18n::weekdayShort(tmv.tm_wday), tmv.tm_mday);
        }
        lv_label_set_text_fmt(F.dayTemp[d], "%+.0f° / %+.0f°", day.maxC, day.minC);
        setPop(F.dayPop[d], day.popPct);
    }
}

void buildForecast(lv_obj_t* tile) {
    lv_obj_t* hours = theme::cardBox(tile, 456, 136);
    lv_obj_align(hours, LV_ALIGN_TOP_MID, 0, 4);
    lv_obj_set_style_pad_all(hours, 6, 0);
    lv_obj_set_flex_flow(hours, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hours, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    for (int i = 0; i < net_data::FORECAST_HOURS; ++i) {
        lv_obj_t* col = theme::box(hours, 52, 124);
        lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(col, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(col, 3, 0);
        F.temp[i] = theme::label(col, fonts::small(), theme::text(), "");
        F.bar[i] = theme::box(col, 14, 0);
        lv_obj_set_style_radius(F.bar[i], 4, 0);
        lv_obj_set_style_bg_opa(F.bar[i], LV_OPA_COVER, 0);
        F.pop[i] = theme::label(col, fonts::small(), theme::muted(), "");
        F.hour[i] = theme::label(col, fonts::small(), theme::muted(), "");
    }

    lv_obj_t* days = theme::box(tile, 456, 110);
    lv_obj_align(days, LV_ALIGN_TOP_MID, 0, 148);
    lv_obj_set_flex_flow(days, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(days, 8, 0);
    for (int d = 0; d < net_data::FORECAST_DAYS; ++d) {
        lv_obj_t* c = theme::cardBox(days, 108, 104);
        F.dayName[d] = theme::label(c, fonts::small(), theme::muted(), "");
        lv_obj_align(F.dayName[d], LV_ALIGN_TOP_LEFT, 0, 0);
        F.dayTemp[d] = theme::label(c, fonts::small(), theme::text(), "");
        lv_obj_align(F.dayTemp[d], LV_ALIGN_LEFT_MID, 0, 2);
        F.dayPop[d] = theme::label(c, fonts::small(), theme::muted(), "");
        lv_obj_align(F.dayPop[d], LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }

    F.empty = theme::label(tile, fonts::small(), theme::muted(),
                           t("Прогноза пока нет: нужен Wi‑Fi и ключ OpenWeatherMap",
                             "No forecast yet: needs Wi‑Fi and an OpenWeatherMap key"));
    lv_obj_center(F.empty);

    app::onRefresh(tile, refreshForecast);
}

}  // namespace pages
