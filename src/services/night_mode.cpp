// night_mode.cpp — описание модуля в night_mode.h

#include "night_mode.h"

#include <Arduino.h>
#include <time.h>

#include "core/settings.h"
#include "drivers/display.h"
#include "night.h"

namespace night_mode {

static constexpr time_t MIN_VALID_TIME = 1735689600;
static constexpr int DEFAULT_DAY = 200;
static constexpr int DEFAULT_NIGHT = 8;

// Число из настройки 1..255, пусто или мусор — значение по умолчанию.
static uint8_t level(const String& s, int def) {
    const int v = s.toInt();
    return static_cast<uint8_t>(v >= 1 && v <= 255 ? v : def);
}

static void taskBody(void*) {
    bool dimmed = false;       // яркость сейчас ночная (поставили мы)
    uint32_t cfgVersion = settings::version();
    for (;;) {
        const time_t now = time(nullptr);
        struct tm t;
        if (now >= MIN_VALID_TIME && localtime_r(&now, &t) != nullptr) {
            const settings::Config cfg = settings::get();
            // Поменяли bri в настройках — применить днём сразу.
            const bool cfgChanged = settings::version() != cfgVersion;
            cfgVersion = settings::version();
            const night::Window w = night::parse(cfg.night.c_str());
            const bool isNight =
                night::isNight(w, static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min));
            if (isNight && !dimmed) {
                dimmed = true;
                const uint8_t b = level(cfg.nightBri, DEFAULT_NIGHT);
                display::setBrightness(b);
                Serial.printf("Ночной режим: ночь, яркость %u\n", b);
            } else if (!isNight && (dimmed || (cfgChanged && cfg.bri.length() > 0))) {
                // Днём яркость трогаем, только если сами её убавляли или
                // поменяли настройку bri: ползунок на экране не сбивается.
                dimmed = false;
                const uint8_t b = level(cfg.bri, DEFAULT_DAY);
                display::setBrightness(b);
                Serial.printf("Ночной режим: день, яркость %u\n", b);
            } else if (isNight && cfgChanged) {
                display::setBrightness(level(cfg.nightBri, DEFAULT_NIGHT));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20000));
    }
}

void start() {
    // Ядро 0, приоритет 1: одна проверка в 20 с.
    xTaskCreatePinnedToCore(taskBody, "night", 3072, nullptr, 1, nullptr, 0);
}

}  // namespace night_mode
