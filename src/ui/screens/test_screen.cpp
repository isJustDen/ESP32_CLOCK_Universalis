// test_screen.cpp — описание модуля в test_screen.h

#include "test_screen.h"

#include <Arduino.h>
#include <lvgl.h>

#include "drivers/display.h"

namespace test_screen {

// Начальная яркость подсветки 0..255.
static constexpr uint8_t DEFAULT_BRIGHTNESS = 200;

// Элементы, которые обновляются после создания. static внутри файла:
// снаружи их никто не видит, это не «глобальные переменные на весь проект».
static lv_obj_t* s_uptimeLabel = nullptr;
static lv_obj_t* s_touchLabel  = nullptr;
static lv_obj_t* s_touchMark   = nullptr;
static lv_obj_t* s_memLabel    = nullptr;

// --- Экран 1: время работы ------------------------------------------------------
// Таймер LVGL раз в секунду меняет текст. LVGL перерисует только
// прямоугольник с цифрами, а не весь экран — поэтому мерцания нет.
static void uptimeTimerCb(lv_timer_t* timer) {
    (void)timer;
    uint32_t s = millis() / 1000;
    lv_label_set_text_fmt(s_uptimeLabel, "%02lu:%02lu:%02lu",
                          (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
                          (unsigned long)(s % 60));
}

static void buildClockTile(lv_obj_t* tile) {
    lv_obj_t* title = lv_label_create(tile);
    lv_label_set_text(title, "AegisDesk v2 - stage 2");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    s_uptimeLabel = lv_label_create(tile);
    lv_obj_set_style_text_font(s_uptimeLabel, &lv_font_montserrat_48, 0);
    lv_label_set_text(s_uptimeLabel, "00:00:00");
    lv_obj_center(s_uptimeLabel);

    lv_obj_t* hint = lv_label_create(tile);
    lv_label_set_text(hint, "uptime  |  swipe left " LV_SYMBOL_RIGHT);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -16);

    lv_timer_create(uptimeTimerCb, 1000, nullptr);
}

// --- Экран 2: проверка тача ------------------------------------------------------
// Событие PRESSING приходит, пока палец на экране. Ставим метку в точку касания.
static void touchAreaCb(lv_event_t* e) {
    lv_indev_t* indev = lv_indev_active();
    if (indev == nullptr) {
        return;
    }
    lv_point_t p;
    lv_indev_get_point(indev, &p);

    // Координаты точки на экране -> координаты внутри плитки (у неё свой отсчёт).
    lv_obj_t* area = static_cast<lv_obj_t*>(lv_event_get_current_target(e));
    lv_area_t coords;
    lv_obj_get_coords(area, &coords);

    lv_obj_set_pos(s_touchMark, p.x - coords.x1 - 6, p.y - coords.y1 - 6);
    lv_obj_set_hidden(s_touchMark, false);
    lv_label_set_text_fmt(s_touchLabel, "x = %d   y = %d", (int)p.x, (int)p.y);
}

static void buildTouchTile(lv_obj_t* tile) {
    lv_obj_t* title = lv_label_create(tile);
    lv_label_set_text(title, "Touch test: tap the corners and the center");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);

    s_touchLabel = lv_label_create(tile);
    lv_obj_set_style_text_font(s_touchLabel, &lv_font_montserrat_28, 0);
    lv_label_set_text(s_touchLabel, "x = -   y = -");
    lv_obj_align(s_touchLabel, LV_ALIGN_BOTTOM_MID, 0, -8);

    // Метки-ориентиры в углах и центре: куда нажимать для проверки точности.
    const lv_align_t spots[] = {LV_ALIGN_TOP_LEFT, LV_ALIGN_TOP_RIGHT, LV_ALIGN_CENTER,
                                LV_ALIGN_BOTTOM_LEFT, LV_ALIGN_BOTTOM_RIGHT};
    for (lv_align_t a : spots) {
        lv_obj_t* dot = lv_obj_create(tile);
        lv_obj_set_size(dot, 10, 10);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_palette_main(LV_PALETTE_GREY), 0);
        lv_obj_set_clickable(dot, false);
        int dx = (a == LV_ALIGN_TOP_LEFT || a == LV_ALIGN_BOTTOM_LEFT) ? 20
               : (a == LV_ALIGN_CENTER) ? 0 : -20;
        int dy = (a == LV_ALIGN_TOP_LEFT || a == LV_ALIGN_TOP_RIGHT) ? 40
               : (a == LV_ALIGN_CENTER) ? 0 : -50;
        lv_obj_align(dot, a, dx, dy);
    }

    // Метка касания: жёлтый кружок, до первого нажатия скрыт.
    s_touchMark = lv_obj_create(tile);
    lv_obj_set_size(s_touchMark, 12, 12);
    lv_obj_set_style_radius(s_touchMark, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_touchMark, lv_palette_main(LV_PALETTE_YELLOW), 0);
    lv_obj_set_style_border_width(s_touchMark, 0, 0);
    lv_obj_set_clickable(s_touchMark, false);
    lv_obj_set_hidden(s_touchMark, true);

    // Сама плитка ловит касания. Листание при этом работает: tileview
    // распознаёт горизонтальный жест, а короткие касания достаются нам.
    lv_obj_add_event_cb(tile, touchAreaCb, LV_EVENT_PRESSING, nullptr);
}

// --- Экран 3: яркость и память ---------------------------------------------------
static void brightnessCb(lv_event_t* e) {
    lv_obj_t* slider = static_cast<lv_obj_t*>(lv_event_get_target(e));
    display::setBrightness(static_cast<uint8_t>(lv_slider_get_value(slider)));
}

static void memTimerCb(lv_timer_t* timer) {
    (void)timer;
    lv_label_set_text_fmt(s_memLabel, "SRAM free: %lu KB\nPSRAM free: %lu KB",
                          (unsigned long)(ESP.getFreeHeap() / 1024),
                          (unsigned long)(ESP.getFreePsram() / 1024));
}

static void buildSettingsTile(lv_obj_t* tile) {
    lv_obj_t* title = lv_label_create(tile);
    lv_label_set_text(title, LV_SYMBOL_LEFT " Backlight");
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    lv_obj_t* slider = lv_slider_create(tile);
    lv_obj_set_width(slider, 360);
    lv_slider_set_range(slider, 5, 255);  // не 0: экран не гаснет «насовсем»
    lv_slider_set_value(slider, DEFAULT_BRIGHTNESS, LV_ANIM_OFF);
    lv_obj_align(slider, LV_ALIGN_TOP_MID, 0, 80);
    lv_obj_add_event_cb(slider, brightnessCb, LV_EVENT_VALUE_CHANGED, nullptr);

    s_memLabel = lv_label_create(tile);
    lv_obj_align(s_memLabel, LV_ALIGN_CENTER, 0, 40);
    memTimerCb(nullptr);
    lv_timer_create(memTimerCb, 2000, nullptr);
}

void build() {
    // tileview — набор «плиток», между которыми листают жестом.
    lv_obj_t* tv = lv_tileview_create(lv_screen_active());
    // Полосу прокрутки не показываем: на маленьком экране она мешает.
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    // Аргументы: столбец, строка, куда можно уйти с этой плитки.
    lv_obj_t* t1 = lv_tileview_add_tile(tv, 0, 0, LV_DIR_RIGHT);
    lv_obj_t* t2 = lv_tileview_add_tile(tv, 1, 0, LV_DIR_HOR);  // HOR = влево и вправо
    lv_obj_t* t3 = lv_tileview_add_tile(tv, 2, 0, LV_DIR_LEFT);

    buildClockTile(t1);
    buildTouchTile(t2);
    buildSettingsTile(t3);

    display::setBrightness(DEFAULT_BRIGHTNESS);
}

}  // namespace test_screen
