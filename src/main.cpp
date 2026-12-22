// =============================================================================
//  AegisDesk v2 — main.cpp (этап 9: новый интерфейс, два языка, Wi‑Fi и время с экрана)
// =============================================================================
//  Что делает:
//    1. Печатает отчёт о плате и проверяет PSRAM (этап 1).
//    2. Запускает I2C и один раз сканирует шину (этап 1).
//    3. Запускает дисплей, показывает цветные полосы, загружает или
//       проводит калибровку тача (этап 2).
//    4. Запускает задачи (этап 3):
//         sensors — раз в секунду опрашивает датчики (ядро 0),
//         input   — каждые 2 мс читает энкодер и тумблеры (ядро 0),
//         net     — Wi-Fi, время из интернета, погода, курсы, крипта (ядро 0),
//         telegram — тревоги, сводки, команды бота (ядро 0),
//         web     — страницы состояния и настроек на плате (ядро 0),
//         audio   — радио, ответы голосом, запись с микрофона (ядро 0),
//         voice   — отправка вопроса на сервер голоса (ядро 0),
//         ui      — LVGL и экраны (ядро 1).
//    5. В loop() принимает команды из монитора порта (help, set, status).
//       Задачи обмениваются данными только через core/state.
//
//  Почему так:
//    main.cpp только запускает модули по порядку, логики в нём нет.
//    Каждый модуль можно проверить и заменить отдельно.
//    Повторный скан I2C из этапа 2 убран: теперь задача датчиков сама
//    раз в 30 с ищет датчики, которых не было, и пишет это в лог.
//
//  С чем связан:
//    core/board_info, core/state, core/settings, core/serial_console,
//    core/sensor_task, core/input_task, services/net_task,
//    services/telegram_task, services/web_server, core/alerts,
//    services/audio, services/voice,
//    drivers/i2c_bus, drivers/display, ui/lvgl_port, ui/app (интерфейс).
//
//  Как проверить:
//    docs/stage3_sensors.md, docs/stage4_network.md, docs/stage5_telegram_web.md,
//    docs/stage6_sound.md.
//    Перекалибровать тач: держать палец на экране во время цветных полос.
// =============================================================================

#include <Arduino.h>

#include "core/alerts.h"
#include "core/board_info.h"
#include "core/input_task.h"
#include "core/sensor_task.h"
#include "core/serial_console.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/display.h"
#include "drivers/i2c_bus.h"
#include "services/audio.h"
#include "services/cam_stream.h"
#include "core/crash_report.h"
#include "services/camera.h"
#include "services/alarm_radio.h"
#include "services/history_log.h"
#include "services/led_strip.h"
#include "services/night_mode.h"
#include "services/net_task.h"
#include "services/ota_github.h"
#include "services/telegram_task.h"
#include "services/voice.h"
#include "services/web_server.h"
#include "services/reminders.h"
#include "services/rollback.h"
#include "ui/lvgl_port.h"
#include "ui/app.h"

void setup() {
    Serial.begin(115200);
    // Пауза, чтобы порт USB-OTG успел подключиться к компьютеру после сброса
    // и первые строки не потерялись. Это старт, ничего другого ещё не работает.
    delay(1500);

    Serial.println();
    Serial.println("AegisDesk v2: этап 9 (новый интерфейс, два языка), версия " AEGIS_VERSION);

    board_info::printReport();
    board_info::testPsram();

    state::begin();
    settings::begin();  // Wi-Fi, ключи, часовой пояс из NVS
    alerts::begin();    // очередь тревог для Telegram
    crash_report::check();  // упали в прошлый раз — сообщить в Telegram
    rollback::check();      // новая прошивка не заработала — тоже сообщить

    const bool i2cOk = i2c_bus::begin();
    if (i2cOk) {
        i2c_bus::scan();
        // Задачи стартуют до дисплея: датчикам нужно время прогреться,
        // а если дисплей не запустится, показания всё равно будут в логе.
        sensor_task::start();
        input_task::start();
    }
    // Сеть не зависит от I2C. DS3231 к этому моменту уже прочитан
    // задачей датчиков или будет прочитан чуть позже — net_task это не мешает.
    net_task::start();
    telegram_task::start();
    web_server::start();
    voice::start();     // до audio: audio отдаёт ему записи
    audio::start();
    camera::start();    // сторож тумблера; сама камера включается по запросу
    cam_stream::start();
    history_log::start();  // история за неделю для графиков
    led_strip::start();    // лента: цвет воздуха, мигает при радиации
    reminders::start();    // напоминания (/remind, Главная → 🔔)
    alarm_radio::start();  // будильник с радио

    if (!display::begin()) {
        Serial.println("Дисплей не запустился, интерфейс не стартует");
        return;
    }
    // Палец на экране во время цветных полос = просьба перекалибровать тач.
    display::setupTouch(display::isTouched());

    lvgl_port::start(app::build);
    night_mode::start();   // после дисплея: меняет яркость подсветки
}

void loop() {
    // Вся работа — в задачах. Здесь только команды из монитора порта.
    // 20 мс: набранная строка выполняется сразу, а ядро почти свободно.
    serial_console::poll();
    rollback::poll();  // новая прошивка проработала нормально — оставить её
    vTaskDelay(pdMS_TO_TICKS(20));
}
