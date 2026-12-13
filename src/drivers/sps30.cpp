// sps30.cpp — описание модуля в sps30.h

#include "sps30.h"

#include <Arduino.h>
#include <SensirionI2cSps30.h>
#include <Wire.h>

namespace sps30 {

static SensirionI2cSps30 sensor;
static bool started = false;

bool begin() {
    sensor.begin(Wire, SPS30_I2C_ADDR_69);

    // Если ESP32 перезагрузилась, а датчик продолжает мерить — сначала
    // останавливаем, иначе команда запуска вернёт ошибку.
    sensor.stopMeasurement();
    delay(20);

    uint8_t major = 0;
    uint8_t minor = 0;
    int16_t err = sensor.readFirmwareVersion(major, minor);
    if (err != 0) {
        Serial.printf("SPS30: не отвечает (ошибка %d). Проверь 5 В и SEL на GND\n", err);
        return false;
    }

    err = sensor.startMeasurement(SPS30_OUTPUT_FORMAT_OUTPUT_FORMAT_FLOAT);
    if (err != 0) {
        Serial.printf("SPS30: не запустилось измерение (ошибка %d)\n", err);
        return false;
    }
    Serial.printf("SPS30: запущен, прошивка %u.%u\n", major, minor);
    started = true;
    return true;
}

bool poll(Data& out) {
    if (!started) {
        return false;
    }
    uint16_t ready = 0;
    if (sensor.readDataReadyFlag(ready) != 0 || ready == 0) {
        return false;
    }

    // Счётные концентрации и размер частиц пока не нужны, но функция
    // библиотеки отдаёт всё сразу.
    float nc05, nc1, nc25, nc4, nc10, typicalSize;
    if (sensor.readMeasurementValuesFloat(out.pm1, out.pm25, out.pm4, out.pm10,
                                          nc05, nc1, nc25, nc4, nc10, typicalSize) != 0) {
        return false;
    }
    return true;
}

}  // namespace sps30
