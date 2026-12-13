// =============================================================================
//  theme — единый вид экрана: цвета, карточки, кнопки
// =============================================================================
//  Что делает:
//    Набор маленьких функций, из которых собраны все страницы: тёмный фон,
//    скруглённые карточки, крупные кнопки под палец, цвета уровней
//    (зелёный/жёлтый/красный). Страницы не задают цвета сами — только через
//    эти функции, поэтому всё выглядит одинаково.
//
//  Почему так:
//    Один раз подобранный стиль легко поменять в одном месте. Те же цвета
//    стоят в CSS веб-страницы (services/web_server, pageStart).
//
//  С чем связан:
//    ui/fonts, ui/app, ui/pages/*.
//
//  Как проверить:
//    Внешний вид на экране; docs/stage9_ui.md.
// =============================================================================
#pragma once

#include <lvgl.h>

#include "air_quality.h"

namespace theme {

// Палитра (её же повторяет CSS веб-страницы).
lv_color_t bg();        // #0E1116 фон
lv_color_t card();      // #1A2029 карточка
lv_color_t cardHi();    // #242C38 нажатая/выделенная
lv_color_t accent();    // #2EC4B6 бирюзовый: кнопки, активное
lv_color_t text();      // #E8EDF2
lv_color_t muted();     // #8A96A3 подписи
lv_color_t good();      // #3DDC84
lv_color_t warn();      // #FFB020
lv_color_t bad();       // #FF4D4F

lv_color_t levelColor(air_quality::Level level);

// Применить тему к экрану (фон, шрифт по умолчанию).
void apply(lv_obj_t* screen);

// Прозрачный контейнер без рамок и прокрутки (для раскладки).
lv_obj_t* box(lv_obj_t* parent, int32_t w, int32_t h);

// Карточка: тёмно-серый прямоугольник со скруглением, без прокрутки.
lv_obj_t* cardBox(lv_obj_t* parent, int32_t w, int32_t h);

// Подпись заданным шрифтом и цветом.
lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* text = "");

// Кнопка с текстом. userData уходит в обработчик (lv_event_get_user_data).
lv_obj_t* button(lv_obj_t* parent, const char* text, lv_event_cb_t cb, void* userData = nullptr,
                 bool primary = true);

}  // namespace theme
