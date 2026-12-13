// led_strip.cpp — описание модуля в led_strip.h

#include "led_strip.h"

#include <Arduino.h>
#include <time.h>

#include "core/settings.h"
#include "core/state.h"
#include "led_logic.h"
#include "night.h"
#include "pins.h"

namespace led_strip {

static constexpr int MAX_LEDS = 60;          // буфер ~5,6 КБ во внутренней памяти
static constexpr uint8_t DEFAULT_BRI = 64;
static constexpr uint32_t PERIOD_MS = 50;
static constexpr uint32_t REFRESH_MS = 5000;  // повтор раз в 5 с: на случай помехи на линии
static constexpr time_t MIN_VALID_TIME = 1735689600;

// RMT: такт 10 МГц = 100 нс. WS2812: «0» = 0,4 мкс высокий + 0,85 мкс низкий,
// «1» = 0,8 мкс + 0,45 мкс. Допуск у ленты ±150 нс.
static const rmt_data_t WS_ZERO = {{4, 1, 8, 0}};
static const rmt_data_t WS_ONE = {{8, 1, 4, 0}};

static rmt_data_t s_buf[MAX_LEDS * 24];

static void send(int count, led_logic::Rgb c) {
    // Порядок у WS2812: зелёный, красный, синий; старший бит первым.
    const uint8_t bytes[3] = {c.g, c.r, c.b};
    rmt_data_t* p = s_buf;
    for (int i = 0; i < count; ++i) {
        for (uint8_t v : bytes) {
            for (int bit = 7; bit >= 0; --bit) {
                *p++ = (v >> bit) & 1 ? WS_ONE : WS_ZERO;
            }
        }
    }
    rmtWrite(pins::LED_STRIP, s_buf, count * 24, 100);
}

static bool nightNow(const String& nightSetting) {
    const time_t now = time(nullptr);
    struct tm t;
    if (now < MIN_VALID_TIME || localtime_r(&now, &t) == nullptr) return false;
    return night::isNight(night::parse(nightSetting.c_str()),
                          static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min));
}

static void taskBody(void*) {
    if (!rmtInit(pins::LED_STRIP, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, 10000000)) {
        Serial.println("Лента: RMT не запустился");
        vTaskDelete(nullptr);
        return;
    }
    int lastCount = -1;
    led_logic::Rgb last;
    uint32_t lastSendMs = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(PERIOD_MS));
        const settings::Config cfg = settings::get();
        int count = cfg.leds.toInt();
        if (count < 0) count = 0;
        if (count > MAX_LEDS) count = MAX_LEDS;
        const int briSet = cfg.ledBri.toInt();
        const uint8_t bri = briSet >= 1 && briSet <= 255 ? briSet : DEFAULT_BRI;

        const state::Snapshot s = state::get();
        const uint32_t nowMs = millis();
        led_logic::Rgb c = led_logic::baseColor(s.airResult.overall, s.radAlarm, nowMs);
        if (!s.radAlarm && nightNow(cfg.night)) {
            c = led_logic::Rgb{};  // ночью только тревога радиации
        }
        c = led_logic::scale(c, s.radAlarm ? 255 : bri);

        // Число светодиодов уменьшили — сначала гасим старые «хвосты».
        if (lastCount > count) {
            send(lastCount, led_logic::Rgb{});
        }
        const bool changed = count != lastCount || c.r != last.r || c.g != last.g || c.b != last.b;
        if (count > 0 && (changed || nowMs - lastSendMs >= REFRESH_MS)) {
            send(count, c);
            lastSendMs = nowMs;
        }
        if (count != lastCount) {
            Serial.printf("Лента: %d светодиодов%s\n", count, count == 0 ? " (выключена)" : "");
        }
        lastCount = count;
        last = c;
    }
}

void start() {
    // Ядро 0, приоритет 1: 20 проверок в секунду, работа — микросекунды.
    xTaskCreatePinnedToCore(taskBody, "leds", 3072, nullptr, 1, nullptr, 0);
}

}  // namespace led_strip
