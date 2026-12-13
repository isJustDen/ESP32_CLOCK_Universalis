// test_screen.cpp — описание модуля в test_screen.h

#include "test_screen.h"

#include <Arduino.h>
#include <lvgl.h>

#include <time.h>

#include "drivers/display.h"
#include "ui/fonts.h"
#include "core/state.h"
#include "ui/screens/info_screens.h"
#include "ui/screens/sensors_screen.h"

namespace test_screen {

// Начальная яркость подсветки 0..255.
static constexpr uint8_t DEFAULT_BRIGHTNESS = 200;

// Элементы, которые обновляются после создания. static внутри файла:
// снаружи их никто не видит, это не «глобальные переменные на весь проект».
static lv_obj_t* s_uptimeLabel = nullptr;
static lv_obj_t* s_clockHint   = nullptr;
static lv_obj_t* s_status      = nullptr;
static lv_obj_t* s_touchLabel  = nullptr;
static lv_obj_t* s_touchMark   = nullptr;
static lv_obj_t* s_memLabel    = nullptr;

// --- Экран 1: часы ---------------------------------------------------------------
// Таймер LVGL раз в секунду меняет текст. LVGL перерисует только
// прямоугольник с цифрами, а не весь экран — поэтому мерцания нет.
// Время раньше 2025 года = часы ещё не выставлены (нет DS3231 и интернета):
// тогда показываем время работы с момента включения.
static constexpr time_t MIN_VALID_TIME = 1735689600;  // 2025-01-01 UTC

// Строка состояния под часами: Wi-Fi, погода и итог по воздуху коротко.
static void updateStatusLine() {
    const state::Snapshot s = state::get();
    if (s.apActive) {
        // Первая настройка: подключиться к сети платы и открыть страницу.
        lv_label_set_text_fmt(s_status, "Настройка: Wi-Fi %s, пароль %s, http://192.168.4.1",
                              s.apSsid, s.apPass);
        return;
    }
    // Голосовой вопрос: что услышано и ответ (на время вопроса и ответа).
    if (s.sound == state::SoundMode::Listening || s.sound == state::SoundMode::Thinking ||
        s.sound == state::SoundMode::Speaking) {
        if (s.voiceHeard[0]) {
            lv_label_set_text_fmt(s_status, "«%s» — %s", s.voiceHeard, s.voiceReply);
        } else {
            lv_label_set_text(s_status, s.voiceReply);
        }
        return;
    }
    // Радио: станция и песня.
    if (s.sound == state::SoundMode::Radio) {
        lv_label_set_text_fmt(s_status, "Радио: %s%s%s   Громкость %d", s.radioName,
                              s.streamTitle[0] ? " — " : "", s.streamTitle, s.volume);
        return;
    }
    char wifi[40];
    if (!s.wifiConfigured) {
        snprintf(wifi, sizeof(wifi), "Wi-Fi не настроен");
    } else if (s.wifiConnected) {
        snprintf(wifi, sizeof(wifi), "%s", s.ip);  // адрес веб-страницы
    } else {
        snprintf(wifi, sizeof(wifi), "Нет Wi-Fi");
    }
    char weather[48] = "";
    if (s.weather.valid) {
        snprintf(weather, sizeof(weather), "   %+.0f°, %s", s.weather.tempC, s.weather.description);
    }
    lv_label_set_text_fmt(s_status, "%s%s   Воздух: %s", wifi, weather,
                          air_quality::levelName(s.airResult.overall));
}

static void clockTimerCb(lv_timer_t* timer) {
    (void)timer;
    const time_t now = time(nullptr);
    if (now >= MIN_VALID_TIME) {
        // Местное время: часовой пояс задан в настройках (TZ, core/settings).
        static const char* const DAYS[7] = {"воскресенье", "понедельник", "вторник", "среда",
                                            "четверг", "пятница", "суббота"};
        static const char* const MONTHS[12] = {"января", "февраля", "марта", "апреля", "мая",
                                               "июня", "июля", "августа", "сентября",
                                               "октября", "ноября", "декабря"};
        struct tm t;
        localtime_r(&now, &t);
        lv_label_set_text_fmt(s_uptimeLabel, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
        lv_label_set_text_fmt(s_clockHint, "%d %s, %s", t.tm_mday, MONTHS[t.tm_mon], DAYS[t.tm_wday]);
        updateStatusLine();
        return;
    }
    const uint32_t s = millis() / 1000;
    lv_label_set_text_fmt(s_uptimeLabel, "%02lu:%02lu:%02lu",
                          (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
                          (unsigned long)(s % 60));
    lv_label_set_text(s_clockHint, "Часы не выставлены: время с включения");
    updateStatusLine();
}

static void buildClockTile(lv_obj_t* tile) {
    lv_obj_t* title = lv_label_create(tile);
    lv_label_set_text(title, "AegisDesk v2");
    lv_obj_set_style_text_font(title, fonts::large(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    s_uptimeLabel = lv_label_create(tile);
    lv_obj_set_style_text_font(s_uptimeLabel, fonts::huge(), 0);
    lv_label_set_text(s_uptimeLabel, "00:00:00");
    lv_obj_center(s_uptimeLabel);

    s_clockHint = lv_label_create(tile);
    lv_obj_set_style_text_font(s_clockHint, fonts::normal(), 0);
    lv_label_set_text(s_clockHint, "");
    lv_obj_align(s_clockHint, LV_ALIGN_BOTTOM_MID, 0, -40);

    s_status = lv_label_create(tile);
    lv_obj_set_style_text_font(s_status, fonts::small(), 0);
    lv_obj_set_style_text_color(s_status, lv_palette_lighten(LV_PALETTE_GREY, 1), 0);
    lv_label_set_text(s_status, "");
    lv_obj_align(s_status, LV_ALIGN_BOTTOM_MID, 0, -12);

    clockTimerCb(nullptr);
    lv_timer_create(clockTimerCb, 1000, nullptr);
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
    lv_label_set_text(title, "Проверка тача: нажимай на точки");
    lv_obj_set_style_text_font(title, fonts::normal(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 8);

    s_touchLabel = lv_label_create(tile);
    lv_obj_set_style_text_font(s_touchLabel, fonts::large(), 0);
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
    lv_label_set_text_fmt(s_memLabel, "Свободно SRAM: %lu КБ\nСвободно PSRAM: %lu КБ",
                          (unsigned long)(ESP.getFreeHeap() / 1024),
                          (unsigned long)(ESP.getFreePsram() / 1024));
}

static void buildSettingsTile(lv_obj_t* tile) {
    lv_obj_t* title = lv_label_create(tile);
    lv_label_set_text(title, "Подсветка");
    lv_obj_set_style_text_font(title, fonts::large(), 0);
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 16);

    lv_obj_t* slider = lv_slider_create(tile);
    lv_obj_set_width(slider, 360);
    lv_slider_set_range(slider, 5, 255);  // не 0: экран не гаснет «насовсем»
    lv_slider_set_value(slider, DEFAULT_BRIGHTNESS, LV_ANIM_OFF);
    lv_obj_align(slider, LV_ALIGN_TOP_MID, 0, 80);
    lv_obj_add_event_cb(slider, brightnessCb, LV_EVENT_VALUE_CHANGED, nullptr);

    s_memLabel = lv_label_create(tile);
    lv_obj_set_style_text_font(s_memLabel, fonts::normal(), 0);
    lv_obj_align(s_memLabel, LV_ALIGN_CENTER, 0, 40);
    memTimerCb(nullptr);
    lv_timer_create(memTimerCb, 2000, nullptr);
}

void build() {
    // Шрифты первыми: экраны ниже уже ими пользуются.
    fonts::begin();

    // tileview — набор «плиток», между которыми листают жестом.
    lv_obj_t* tv = lv_tileview_create(lv_screen_active());
    // Полосу прокрутки не показываем: на маленьком экране она мешает.
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);

    // Аргументы: столбец, строка, куда можно уйти с этой плитки.
    // Порядок: Часы, Датчики, Погода, Рынки, Тач, Подсветка.
    lv_obj_t* tClock   = lv_tileview_add_tile(tv, 0, 0, LV_DIR_RIGHT);
    lv_obj_t* tSensors = lv_tileview_add_tile(tv, 1, 0, LV_DIR_HOR);  // HOR = влево и вправо
    lv_obj_t* tWeather = lv_tileview_add_tile(tv, 2, 0, LV_DIR_HOR);
    lv_obj_t* tMarkets = lv_tileview_add_tile(tv, 3, 0, LV_DIR_HOR);
    lv_obj_t* tTouch   = lv_tileview_add_tile(tv, 4, 0, LV_DIR_HOR);
    lv_obj_t* tLight   = lv_tileview_add_tile(tv, 5, 0, LV_DIR_LEFT);

    buildClockTile(tClock);
    sensors_screen::build(tSensors);
    info_screens::buildWeather(tWeather);
    info_screens::buildMarkets(tMarkets);
    buildTouchTile(tTouch);
    buildSettingsTile(tLight);

    display::setBrightness(DEFAULT_BRIGHTNESS);
}

}  // namespace test_screen
