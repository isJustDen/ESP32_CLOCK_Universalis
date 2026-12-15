// =============================================================================
//  Воздух: итог, совет и 8 карточек показаний
// =============================================================================
//  Сверху — уровень (цветом) и совет. Ниже сетка 4 x 2: CO₂, PM2.5,
//  температура, влажность, VOC, NOx, радиация и свой фон. У CO₂ и PM2.5
//  слева цветная полоска уровня. Внизу — каких датчиков нет.
// =============================================================================

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/i18n.h"
#include "core/state.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

enum AirCell { A_CO2, A_PM25, A_TEMP, A_HUM, A_VOC, A_NOX, A_RAD, A_BASE, A_COUNT };

static struct {
    lv_obj_t* level;
    lv_obj_t* advice;
    lv_obj_t* value[A_COUNT];
    lv_obj_t* stripe[A_COUNT];
    lv_obj_t* missing;
} A;

static void setCell(AirCell id, float v, int decimals, const char* unit) {
    if (isnan(v)) {
        lv_label_set_text(A.value[id], "—");
    } else {
        lv_label_set_text_fmt(A.value[id], "%.*f %s", decimals, v, unit);
    }
}

static void refreshAir() {
    const state::Snapshot s = state::get();
    const air_quality::Level lvl = s.airResult.overall;
    lv_label_set_text(A.level, i18n::en() ? air_quality::levelNameEn(lvl) : air_quality::levelName(lvl));
    lv_obj_set_style_text_color(A.level, theme::levelColor(lvl), 0);
    lv_label_set_text(A.advice, i18n::en() ? air_quality::adviceEn(s.airResult) : s.airResult.advice);

    setCell(A_CO2, s.air.co2Ppm, 0, "ppm");
    setCell(A_PM25, s.air.pm25, 1, t("мкг/м³", "µg/m³"));
    setCell(A_TEMP, s.air.temperatureC, 1, "°C");
    setCell(A_HUM, s.air.humidityPct, 0, "%");
    setCell(A_VOC, s.air.vocIndex, 0, "");
    setCell(A_NOX, s.air.noxIndex, 0, "");
    // Трубка молчит — число на экране ничего не значит: показываем «—».
    setCell(A_RAD, s.radTubeOk ? s.radDynamic : NAN, 1, t("мкР/ч", "µR/h"));
    setCell(A_BASE, s.radBaseline, 1, t("мкР/ч", "µR/h"));

    const air_quality::Thresholds th;
    lv_obj_set_style_bg_color(A.stripe[A_CO2], theme::levelColor(air_quality::rateUpper(s.air.co2Ppm, th.co2)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_PM25], theme::levelColor(air_quality::rateUpper(s.air.pm25, th.pm25)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_VOC], theme::levelColor(air_quality::rateUpper(s.air.vocIndex, th.voc)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_NOX], theme::levelColor(air_quality::rateUpper(s.air.noxIndex, th.nox)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_TEMP], theme::levelColor(air_quality::rateBand(s.air.temperatureC, th.temperature)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_HUM], theme::levelColor(air_quality::rateBand(s.air.humidityPct, th.humidity)), 0);
    lv_obj_set_style_bg_color(A.stripe[A_RAD], s.radAlarm ? theme::bad() : theme::good(), 0);
    lv_obj_set_style_bg_color(A.stripe[A_BASE], theme::muted(), 0);

    char buf[96] = "";
    struct { bool ok; const char* name; } mods[] = {
        {s.hasScd40, "SCD40"}, {s.hasSgp41, "SGP41"}, {s.hasSps30, "SPS30"},
        {s.hasRadsens, "RadSens"}, {s.hasRtc, "DS3231"},
    };
    for (const auto& m : mods) {
        if (!m.ok) {
            if (buf[0]) strncat(buf, ", ", sizeof(buf) - strlen(buf) - 1);
            strncat(buf, m.name, sizeof(buf) - strlen(buf) - 1);
        }
    }
    if (buf[0]) {
        lv_label_set_text_fmt(A.missing, t("Не найдены: %s", "Not found: %s"), buf);
    } else {
        lv_label_set_text(A.missing, t("Все датчики на месте", "All sensors present"));
    }
}

static void makeAirCell(lv_obj_t* grid, AirCell id, const char* title) {
    lv_obj_t* c = theme::cardBox(grid, 106, 82);
    lv_obj_set_style_pad_left(c, 14, 0);
    A.stripe[id] = theme::box(c, 4, 50);
    lv_obj_set_style_radius(A.stripe[id], 2, 0);
    lv_obj_set_style_bg_opa(A.stripe[id], LV_OPA_COVER, 0);
    lv_obj_align(A.stripe[id], LV_ALIGN_LEFT_MID, -9, 0);
    lv_obj_t* l = theme::label(c, fonts::small(), theme::muted(), title);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 0);
    A.value[id] = theme::label(c, fonts::normal(), theme::text(), "—");
    lv_obj_align(A.value[id], LV_ALIGN_BOTTOM_LEFT, 0, 0);
}

void buildAir(lv_obj_t* tile) {
    A.level = theme::label(tile, fonts::large(), theme::muted(), "");
    lv_obj_align(A.level, LV_ALIGN_TOP_LEFT, 12, 0);
    A.advice = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_set_width(A.advice, 300);
    lv_label_set_long_mode(A.advice, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_align(A.advice, LV_ALIGN_TOP_RIGHT, -12, 10);
    lv_obj_set_style_text_align(A.advice, LV_TEXT_ALIGN_RIGHT, 0);

    lv_obj_t* grid = theme::box(tile, 480, 176);
    lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, 42);
    lv_obj_set_style_pad_hor(grid, 12, 0);
    lv_obj_set_style_pad_gap(grid, 8, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);

    makeAirCell(grid, A_CO2, "CO₂");
    makeAirCell(grid, A_PM25, "PM2.5");
    makeAirCell(grid, A_TEMP, t("Температура", "Temperature"));
    makeAirCell(grid, A_HUM, t("Влажность", "Humidity"));
    makeAirCell(grid, A_VOC, "VOC");
    makeAirCell(grid, A_NOX, "NOx");
    makeAirCell(grid, A_RAD, t("Радиация", "Radiation"));
    makeAirCell(grid, A_BASE, t("Свой фон", "Background"));

    A.missing = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_align(A.missing, LV_ALIGN_BOTTOM_LEFT, 12, -10);

    app::onRefresh(tile, refreshAir);
}

}  // namespace pages
