// =============================================================================
//  AegisDesk v2 — main.cpp (этап 2: дисплей, тач, LVGL)
// =============================================================================
//  Что делает:
//    1. Печатает отчёт о плате и проверяет PSRAM (этап 1).
//    2. Запускает I2C и сканирует шину (этап 1).
//    3. Запускает дисплей, показывает цветные полосы, загружает или
//       проводит калибровку тача.
//    4. Запускает LVGL в отдельной задаче ui с тестовыми экранами.
//    5. В loop() раз в 30 с повторяет скан I2C — удобно подключать
//       датчики по одному и смотреть в лог.
//
//  Почему так:
//    main.cpp только запускает модули по порядку, логики в нём нет.
//    Каждый модуль можно проверить и заменить отдельно.
//
//  С чем связан:
//    core/board_info, drivers/i2c_bus, drivers/display, ui/lvgl_port,
//    ui/screens/test_screen.
//
//  Как проверить:
//    docs/stage2_display.md.
//    Перекалибровать тач: держать палец на экране во время цветных полос.
// =============================================================================

#include <Arduino.h>

#include "core/board_info.h"
#include "drivers/display.h"
#include "drivers/i2c_bus.h"
#include "ui/lvgl_port.h"
#include "ui/screens/test_screen.h"

// Период повторного скана I2C. Таймер на millis(), а не delay().
static constexpr uint32_t SCAN_PERIOD_MS = 30000;
static uint32_t lastScanMs = 0;

void setup() {
    Serial.begin(115200);
    // Пауза, чтобы порт USB-OTG успел подключиться к компьютеру после сброса
    // и первые строки не потерялись. Это старт, ничего другого ещё не работает.
    delay(1500);

    Serial.println();
    Serial.println("AegisDesk v2: этап 2 (дисплей, тач, LVGL)");

    board_info::printReport();
    board_info::testPsram();

    if (i2c_bus::begin()) {
        i2c_bus::scan();
    }
    lastScanMs = millis();

    if (!display::begin()) {
        Serial.println("Дисплей не запустился, интерфейс не стартует");
        return;
    }
    // Палец на экране во время цветных полос = просьба перекалибровать тач.
    display::setupTouch(display::isTouched());

    lvgl_port::start(test_screen::build);
}

void loop() {
    uint32_t now = millis();
    if (now - lastScanMs >= SCAN_PERIOD_MS) {
        lastScanMs = now;
        i2c_bus::scan();
    }
    // loop() крутится в своей задаче на ядре 1, как и ui. Отдаём ядро,
    // чтобы не съедать время у интерфейса впустую.
    vTaskDelay(pdMS_TO_TICKS(100));
}
