// i2c_bus.cpp — описание модуля в i2c_bus.h

#include "i2c_bus.h"

#include <Arduino.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "pins.h"

namespace i2c_bus {

// Таблица известных адресов. Источник: «Состав железа» в ТЗ.
// Хранится как массив пар, а не switch, чтобы новый модуль добавлялся одной строкой.
struct KnownDevice {
    uint8_t address;
    const char* name;
};

static constexpr KnownDevice KNOWN_DEVICES[] = {
    {0x20, "PCF8574, энкодер и тумблеры"},
    {0x30, "Камера OV2640 (SCCB)"},
    {0x3C, "Камера OV3660/OV5640 (SCCB)"},
    {0x36, "MAX17048, заряд аккумулятора (этап резерва)"},
    {0x57, "EEPROM на модуле DS3231 (ZS-042)"},
    {0x59, "SGP41, VOC/NOx"},
    {0x62, "SCD40, CO2/T/RH"},
    {0x66, "RadSens, радиация"},
    {0x68, "DS3231, часы реального времени"},
    {0x69, "SPS30, пыль"},
};

static SemaphoreHandle_t s_lock = nullptr;

void lock() {
    if (s_lock != nullptr) xSemaphoreTakeRecursive(s_lock, portMAX_DELAY);
}

void unlock() {
    if (s_lock != nullptr) xSemaphoreGiveRecursive(s_lock);
}

bool begin() {
    if (s_lock == nullptr) s_lock = xSemaphoreCreateRecursiveMutex();
    // Wire.begin(SDA, SCL, частота). Возвращает false, если пины недопустимы
    // или драйвер не смог запуститься.
    bool ok = Wire.begin(pins::I2C_SDA, pins::I2C_SCL, pins::I2C_FREQ_HZ);
    Serial.printf("I2C:            SDA=GPIO%d SCL=GPIO%d %lu кГц -> %s\n",
                  pins::I2C_SDA, pins::I2C_SCL,
                  (unsigned long)(pins::I2C_FREQ_HZ / 1000), ok ? "OK" : "ОШИБКА");
    return ok;
}

const char* deviceName(uint8_t address) {
    for (const KnownDevice& dev : KNOWN_DEVICES) {
        if (dev.address == address) {
            return dev.name;
        }
    }
    return "неизвестно";
}

uint8_t scan() {
    uint8_t found = 0;
    Serial.println("---- Скан I2C ----");

    // 0x00-0x07 и 0x78-0x7F зарезервированы стандартом I2C, их не трогаем.
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        Wire.beginTransmission(addr);
        // endTransmission() возвращает 0, если устройство ответило ACK.
        // 2 = на адрес никто не ответил (NACK) — это норма для пустых адресов.
        // Остальные коды = проблема на шине (замыкание, нет подтяжек).
        uint8_t result = Wire.endTransmission();
        if (result == 0) {
            Serial.printf("  0x%02X  %s\n", addr, deviceName(addr));
            found++;
        } else if (result != 2) {
            Serial.printf("  0x%02X  ошибка шины, код %u\n", addr, result);
        }
    }

    Serial.printf("Найдено устройств: %u\n", found);
    return found;
}

}  // namespace i2c_bus
