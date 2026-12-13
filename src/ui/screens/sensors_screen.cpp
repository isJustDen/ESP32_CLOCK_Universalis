// sensors_screen.cpp — описание модуля в sensors_screen.h

#include "sensors_screen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/state.h"
#include "ui/fonts.h"

namespace sensors_screen {

// Ячейка таблицы: подпись сверху мелко, значение под ней крупнее.
struct Cell {
    lv_obj_t* value = nullptr;
};

enum CellId { CO2, PM25, TEMP, HUM, VOC, NOX, RAD, RAD_BASE, CELL_COUNT };

static Cell s_cells[CELL_COUNT];
static lv_obj_t* s_status = nullptr;   // «Воздух: Хорошо»
static lv_obj_t* s_advice = nullptr;   // совет
static lv_obj_t* s_controls = nullptr; // энкодер и тумблеры
static lv_obj_t* s_missing = nullptr;  // каких датчиков нет

// Цвет итога: зелёный, жёлтый, красный, серый — как светофор.
static lv_color_t levelColor(air_quality::Level level) {
    switch (level) {
        case air_quality::Level::Good:     return lv_palette_main(LV_PALETTE_GREEN);
        case air_quality::Level::Moderate: return lv_palette_main(LV_PALETTE_AMBER);
        case air_quality::Level::Bad:      return lv_palette_main(LV_PALETTE_RED);
        default:                           return lv_palette_main(LV_PALETTE_GREY);
    }
}

// Записать в ячейку число с нужным числом знаков после запятой и единицей.
// NAN -> «—».
static void setValue(CellId id, float v, int decimals, const char* unit) {
    char buf[32];
    if (isnan(v)) {
        snprintf(buf, sizeof(buf), "—");
    } else {
        snprintf(buf, sizeof(buf), "%.*f %s", decimals, v, unit);
    }
    lv_label_set_text(s_cells[id].value, buf);
}

static void makeCell(lv_obj_t* grid, CellId id, const char* title) {
    lv_obj_t* box = lv_obj_create(grid);
    lv_obj_set_size(box, 112, 62);
    lv_obj_set_style_pad_all(box, 4, 0);
    lv_obj_set_style_border_width(box, 0, 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_20, 0);
    lv_obj_set_scrollbar_mode(box, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_scrollable(box, false);
    lv_obj_set_clickable(box, false);  // не мешать листанию плиток

    lv_obj_t* t = lv_label_create(box);
    lv_obj_set_style_text_font(t, fonts::small(), 0);
    lv_obj_set_style_text_color(t, lv_palette_lighten(LV_PALETTE_GREY, 1), 0);
    lv_label_set_text(t, title);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);

    lv_obj_t* v = lv_label_create(box);
    lv_obj_set_style_text_font(v, fonts::normal(), 0);
    lv_label_set_text(v, "—");
    lv_obj_align(v, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    s_cells[id].value = v;
}

static void refresh(lv_timer_t*) {
    const state::Snapshot s = state::get();

    char buf[160];
    snprintf(buf, sizeof(buf), "Воздух: %s", air_quality::levelName(s.airResult.overall));
    lv_label_set_text(s_status, buf);
    lv_obj_set_style_text_color(s_status, levelColor(s.airResult.overall), 0);
    lv_label_set_text(s_advice, s.airResult.advice);

    setValue(CO2, s.air.co2Ppm, 0, "ppm");
    setValue(PM25, s.air.pm25, 1, "мкг");
    setValue(TEMP, s.air.temperatureC, 1, "°C");
    setValue(HUM, s.air.humidityPct, 0, "%");
    setValue(VOC, s.air.vocIndex, 0, "");
    setValue(NOX, s.air.noxIndex, 0, "");
    setValue(RAD, s.radDynamic, 1, "мкР/ч");
    setValue(RAD_BASE, s.radBaseline, 1, "мкР/ч");
    lv_obj_set_style_text_color(s_cells[RAD].value,
                                s.radAlarm ? lv_palette_main(LV_PALETTE_RED)
                                           : lv_color_white(), 0);

    if (s.hasExpander) {
        snprintf(buf, sizeof(buf), "Энкодер: %ld%s   нажатий: %lu / %lu   камера: %s   микрофон: %s",
                 (long)s.encoderCount, s.encoderPressed ? " (нажат)" : "",
                 (unsigned long)s.clicks, (unsigned long)s.longPresses,
                 s.camSwitchOn ? "вкл" : "выкл", s.micSwitchOn ? "вкл" : "выкл");
    } else {
        snprintf(buf, sizeof(buf), "PCF8574 (энкодер, тумблеры) не найден");
    }
    lv_label_set_text(s_controls, buf);

    // Список ненайденных модулей.
    buf[0] = '\0';
    struct { bool ok; const char* name; } mods[] = {
        {s.hasScd40, "SCD40"}, {s.hasSgp41, "SGP41"}, {s.hasSps30, "SPS30"},
        {s.hasRadsens, "RadSens"}, {s.hasRtc, "DS3231"},
    };
    for (const auto& m : mods) {
        if (!m.ok) {
            if (buf[0] != '\0') strncat(buf, ", ", sizeof(buf) - strlen(buf) - 1);
            strncat(buf, m.name, sizeof(buf) - strlen(buf) - 1);
        }
    }
    if (buf[0] == '\0') {
        lv_label_set_text(s_missing, "Все датчики на месте");
    } else {
        lv_label_set_text_fmt(s_missing, "Не найдены: %s", buf);
    }
}

void build(lv_obj_t* parent) {
    s_status = lv_label_create(parent);
    lv_obj_set_style_text_font(s_status, fonts::large(), 0);
    lv_label_set_text(s_status, "Воздух: —");
    lv_obj_align(s_status, LV_ALIGN_TOP_LEFT, 8, 6);

    s_advice = lv_label_create(parent);
    lv_obj_set_style_text_font(s_advice, fonts::small(), 0);
    lv_label_set_text(s_advice, "");
    lv_obj_align(s_advice, LV_ALIGN_TOP_LEFT, 8, 42);

    // Таблица 4 x 2: flex-контейнер сам расставляет ячейки по строкам.
    lv_obj_t* grid = lv_obj_create(parent);
    lv_obj_set_size(grid, 480, 146);
    lv_obj_align(grid, LV_ALIGN_TOP_LEFT, 0, 66);
    lv_obj_set_style_bg_opa(grid, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(grid, 0, 0);
    lv_obj_set_style_pad_all(grid, 4, 0);
    lv_obj_set_style_pad_gap(grid, 6, 0);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_scrollable(grid, false);
    lv_obj_set_clickable(grid, false);

    makeCell(grid, CO2, "CO₂");
    makeCell(grid, PM25, "PM2.5, мкг/м³");
    makeCell(grid, TEMP, "Температура");
    makeCell(grid, HUM, "Влажность");
    makeCell(grid, VOC, "VOC (100 = норма)");
    makeCell(grid, NOX, "NOx (1 = норма)");
    makeCell(grid, RAD, "Радиация");
    makeCell(grid, RAD_BASE, "Свой фон");

    s_controls = lv_label_create(parent);
    lv_obj_set_width(s_controls, 464);
    lv_label_set_long_mode(s_controls, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(s_controls, fonts::small(), 0);
    lv_obj_align(s_controls, LV_ALIGN_TOP_LEFT, 8, 218);

    s_missing = lv_label_create(parent);
    lv_obj_set_width(s_missing, 464);
    lv_obj_set_style_text_font(s_missing, fonts::small(), 0);
    lv_obj_set_style_text_color(s_missing, lv_palette_lighten(LV_PALETTE_GREY, 1), 0);
    lv_obj_align(s_missing, LV_ALIGN_BOTTOM_LEFT, 8, -8);

    refresh(nullptr);
    lv_timer_create(refresh, 1000, nullptr);
}

}  // namespace sensors_screen
