// =============================================================================
//  lv_conf.h — настройки библиотеки интерфейса LVGL 9
// =============================================================================
//  Здесь только то, что отличается от значений по умолчанию. Всё остальное
//  LVGL берёт из своего lv_conf_internal.h. Полный список настроек с
//  пояснениями: .pio/libdeps/aegisdesk/lvgl/lv_conf_template.h
//
//  LVGL находит этот файл благодаря флагам в platformio.ini:
//  -DLV_CONF_INCLUDE_SIMPLE и -I include.
// =============================================================================
#ifndef LV_CONF_H
#define LV_CONF_H

// 16 бит на пиксель (RGB565): столько понимает ST7796 по SPI.
// (В LVGL 9.6 это задаётся форматом, а не устаревшим LV_COLOR_DEPTH.)
#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565

// Память LVGL берёт обычным malloc. На ESP32-S3 с PSRAM крупные куски
// (от 4 КБ) ядро само кладёт в PSRAM, мелкие — во внутреннюю SRAM.
// Так не нужно заранее резервировать фиксированный пул.
#define LV_USE_STDLIB_MALLOC LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF LV_STDLIB_CLIB

// Время для анимаций и таймеров LVGL берём из millis() (см. ui/lvgl_port.cpp).
// Здесь ничего не задаём: используется lv_tick_set_cb().

// Как часто LVGL перерисовывает экран и читает тач, мс.
// 33 мс = ~30 кадров/с: глазу плавно, SPI на 40 МГц успевает.
#define LV_DEF_REFR_PERIOD 33

// Журнал LVGL в Serial: только предупреждения и ошибки.
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 0

// Счётчик кадров и загрузки CPU в углу экрана. Был нужен для отладки
// этапа 2; в готовом интерфейсе выключен. Включить для отладки — 1.
#define LV_USE_SYSMON 0
#define LV_USE_PERF_MONITOR 0

// Встроенные шрифты Montserrat. ВНИМАНИЕ: в них нет кириллицы.
// Нужны как запасные и как источник значков LV_SYMBOL_...
// Русский текст рисуется из TTF (см. ниже и src/ui/fonts.h).
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1
#define LV_FONT_MONTSERRAT_48 1
// Шрифт по умолчанию LVGL сама берёт Montserrat 14 (он включён выше).

// Tiny TTF: LVGL рисует буквы прямо из файла .ttf (с кириллицей).
// Файл лежит в памяти (вшит в прошивку), файловая система не нужна.
#define LV_USE_TINY_TTF 1
#define LV_TINY_TTF_FILE_SUPPORT 0

// Тёмная тема по умолчанию: настольный прибор, ночью не слепит.
#define LV_THEME_DEFAULT_DARK 1

#endif  // LV_CONF_H
