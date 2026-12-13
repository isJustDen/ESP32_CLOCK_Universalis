// pcf8574.cpp — описание модуля в pcf8574.h

#include "pcf8574.h"

#include <Arduino.h>
#include <Wire.h>

#include "i2c_bus.h"
#include "pins.h"

namespace pcf8574 {

namespace ex = pins::expander;

// Ножки, которые работают как выходы.
static constexpr uint8_t OUTPUT_MASK = (1u << ex::AMP_SD) | (1u << ex::LED_CAM_N);

// Что сейчас записано в PCF8574. Входы и резерв — всегда 1.
// Старт: AMP_SD = 0 (усилитель выключен, не шумит), LED_CAM_N = 1 (не горит).
static uint8_t outputs = static_cast<uint8_t>(~OUTPUT_MASK | (1u << ex::LED_CAM_N));

// Wire сам не смешивает посылки разных задач, а Guard не даёт попасть
// посреди запуска камеры (см. i2c_bus.h).
static bool writeByte(uint8_t value) {
    i2c_bus::Guard g;
    Wire.beginTransmission(ex::I2C_ADDR);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool begin() {
    if (!writeByte(outputs)) {
        Serial.println("PCF8574: не отвечает (энкодер и тумблеры не работают)");
        return false;
    }
    Serial.println("PCF8574: готов");
    return true;
}

bool read(uint8_t& pins) {
    i2c_bus::Guard g;
    if (Wire.requestFrom(ex::I2C_ADDR, static_cast<uint8_t>(1)) != 1) {
        return false;
    }
    pins = static_cast<uint8_t>(Wire.read());
    return true;
}

bool setOutput(uint8_t pin, bool level) {
    if (pin > 7 || (OUTPUT_MASK & (1u << pin)) == 0) {
        return false;  // это вход: запись 0 прижала бы его к GND
    }
    if (level) {
        outputs = static_cast<uint8_t>(outputs | (1u << pin));
    } else {
        outputs = static_cast<uint8_t>(outputs & ~(1u << pin));
    }
    return writeByte(outputs);
}

}  // namespace pcf8574
