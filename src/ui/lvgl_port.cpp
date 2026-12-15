// lvgl_port.cpp — описание модуля в lvgl_port.h

#include "lvgl_port.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <lvgl.h>

#include "drivers/display.h"

namespace lvgl_port {

// Высота куска, который LVGL рисует за раз. 40 строк x 480 x 2 байта = 38 КБ.
// Больше — меньше вызовов flush, но больше памяти. 40 — как в ТЗ.
static constexpr int BUF_LINES = 40;
static constexpr size_t BUF_BYTES = display::WIDTH * BUF_LINES * sizeof(uint16_t);

// Параметры задачи ui.
static constexpr uint32_t UI_TASK_STACK = 16384;  // байт; LVGL и растеризация TTF любят стек
static constexpr UBaseType_t UI_TASK_PRIO = 2;    // выше простоя, ниже Wi-Fi
static constexpr BaseType_t UI_TASK_CORE = 1;     // ядро 1: Wi-Fi живёт на ядре 0
static constexpr uint32_t UI_PERIOD_MS = 5;

static BuildUiFn s_buildUi = nullptr;

// --- Время для LVGL -----------------------------------------------------------
// LVGL нужно знать, сколько прошло миллисекунд, чтобы считать анимации.
static uint32_t tickMs() {
    return millis();
}

// --- Вывод на экран -------------------------------------------------------------
// LVGL нарисовала прямоугольник area в буфер px_map. Отправляем его в дисплей.
static void flushCb(lv_display_t* disp, const lv_area_t* area, uint8_t* px_map) {
    const int32_t w = lv_area_get_width(area);
    const int32_t h = lv_area_get_height(area);

    display::Lgfx& d = display::lcd();
    d.startWrite();
    // pushImage с uint16_t* LovyanGFX понимает как RGB565 в порядке байт
    // процессора и сама переставит байты так, как ждёт дисплей.
    d.pushImage(area->x1, area->y1, w, h, reinterpret_cast<uint16_t*>(px_map));
    d.endWrite();

    // Сообщаем LVGL: буфер свободен, можно рисовать дальше.
    // Сейчас вывод блокирующий (ждём конца передачи). Если FPS будет мало,
    // переделаем на DMA с уведомлением по окончании.
    lv_display_flush_ready(disp);
}

// --- Ввод с тача ----------------------------------------------------------------
static volatile uint32_t s_lastTouchMs = 0;
static bool s_swallow = false;  // касание будит экран и дальше не идёт

uint32_t lastTouchMs() { return s_lastTouchMs; }
void poke() { s_lastTouchMs = millis(); }

static void touchReadCb(lv_indev_t* indev, lv_indev_data_t* data) {
    (void)indev;
    uint16_t x = 0;
    uint16_t y = 0;
    // getTouch уже применяет калибровку и поворот экрана.
    const bool touched = display::lcd().getTouch(&x, &y);
    if (touched) {
        s_lastTouchMs = millis();
        // Экран притушен: первое касание только возвращает яркость, чтобы
        // случайно не нажать кнопку, которую в полутьме не видно.
        if (display::dimmed()) {
            display::setDimmed(false);
            s_swallow = true;
        }
    } else {
        s_swallow = false;
    }
    if (touched && !s_swallow) {
        data->point.x = x;
        data->point.y = y;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
}

// --- Журнал LVGL в Serial ---------------------------------------------------------
static void logCb(lv_log_level_t level, const char* buf) {
    (void)level;
    Serial.print("LVGL: ");
    Serial.print(buf);
}

// --- Задача ui ----------------------------------------------------------------------
static void uiTask(void* arg) {
    (void)arg;

    if (s_buildUi != nullptr) {
        s_buildUi();  // строим экраны внутри задачи ui — единственного владельца LVGL
    }

    for (;;) {
        // lv_timer_handler перерисовывает изменившееся, читает тач,
        // крутит анимации. Возвращает, через сколько мс ему нужно снова.
        uint32_t waitMs = lv_timer_handler();
        if (waitMs > UI_PERIOD_MS) {
            waitMs = UI_PERIOD_MS;
        }
        // vTaskDelay, а не delay: отдаём ядро другим задачам на это время.
        vTaskDelay(pdMS_TO_TICKS(waitMs == 0 ? 1 : waitMs));
    }
}

bool start(BuildUiFn buildUi) {
    s_buildUi = buildUi;

    lv_init();
    lv_tick_set_cb(tickMs);
    lv_log_register_print_cb(logCb);

    // Буферы во внутренней памяти, пригодной для DMA.
    void* buf1 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void* buf2 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (buf1 == nullptr || buf2 == nullptr) {
        Serial.println("LVGL:           не хватило памяти под буферы");
        return false;
    }

    lv_display_t* disp = lv_display_create(display::WIDTH, display::HEIGHT);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(disp, flushCb);
    // PARTIAL: LVGL рисует только изменившиеся области, кусками размером с буфер.
    // Именно это убирает мерцание v1, где экран заливался целиком.
    lv_display_set_buffers(disp, buf1, buf2, BUF_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);

    lv_indev_t* touch = lv_indev_create();
    lv_indev_set_type(touch, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(touch, touchReadCb);

    BaseType_t ok = xTaskCreatePinnedToCore(uiTask, "ui", UI_TASK_STACK, nullptr,
                                            UI_TASK_PRIO, nullptr, UI_TASK_CORE);
    Serial.printf("LVGL:           v%d.%d.%d, буферы 2x%u КБ, задача ui -> %s\n",
                  LVGL_VERSION_MAJOR, LVGL_VERSION_MINOR, LVGL_VERSION_PATCH,
                  (unsigned)(BUF_BYTES / 1024), ok == pdPASS ? "OK" : "ОШИБКА");
    return ok == pdPASS;
}

}  // namespace lvgl_port
