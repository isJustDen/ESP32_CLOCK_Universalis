// scd40.cpp — описание модуля в scd40.h

#include "scd40.h"

#include <Arduino.h>
#include <SensirionI2cScd4x.h>
#include <Wire.h>

namespace scd40 {

static SensirionI2cScd4x sensor;
static bool started = false;

bool begin() {
    sensor.begin(Wire, SCD40_I2C_ADDR_62);

    // Ошибки wakeUp и stop не страшны: датчик мог уже спать или не мерить.
    sensor.wakeUp();
    sensor.stopPeriodicMeasurement();  // внутри библиотеки пауза 500 мс
    sensor.reinit();

    uint64_t serial = 0;
    int16_t err = sensor.getSerialNumber(serial);
    if (err != 0) {
        Serial.printf("SCD40: не отвечает (ошибка %d)\n", err);
        return false;
    }

    err = sensor.startPeriodicMeasurement();
    if (err != 0) {
        Serial.printf("SCD40: не запустилось измерение (ошибка %d)\n", err);
        return false;
    }
    Serial.printf("SCD40: запущен, серийный номер %llX\n", (unsigned long long)serial);
    started = true;
    return true;
}

bool poll(Data& out) {
    if (!started) {
        return false;
    }
    bool ready = false;
    if (sensor.getDataReadyStatus(ready) != 0 || !ready) {
        return false;
    }

    uint16_t co2 = 0;
    float t = NAN;
    float rh = NAN;
    if (sensor.readMeasurement(co2, t, rh) != 0) {
        return false;
    }
    // CO2 = 0 датчик выдаёт в первые секунды после запуска — это не измерение.
    if (co2 == 0) {
        return false;
    }
    out.co2Ppm = co2;
    out.temperatureC = t;
    out.humidityPct = rh;
    return true;
}

// Обе команды работают только когда измерение остановлено.
bool calibrate(uint16_t targetPpm, int& correction) {
    if (!started) return false;
    sensor.stopPeriodicMeasurement();  // внутри пауза 500 мс
    uint16_t frc = 0xFFFF;
    const int16_t err = sensor.performForcedRecalibration(targetPpm, frc);
    sensor.startPeriodicMeasurement();
    // 0xFFFF — датчик отказал (обычно мерил меньше 3 минут перед командой).
    if (err != 0 || frc == 0xFFFF) {
        Serial.printf("SCD40: калибровка не удалась (ошибка %d)\n", err);
        return false;
    }
    correction = static_cast<int>(frc) - 0x8000;
    Serial.printf("SCD40: откалиброван на %u ppm, поправка %+d ppm\n", targetPpm, correction);
    return true;
}

bool setAutoCalibration(bool on) {
    if (!started) return false;
    sensor.stopPeriodicMeasurement();
    const int16_t err = sensor.setAutomaticSelfCalibrationEnabled(on ? 1 : 0);
    sensor.startPeriodicMeasurement();
    Serial.printf("SCD40: автокалибровка %s%s\n", on ? "включена" : "выключена",
                  err != 0 ? " — ОШИБКА" : "");
    return err == 0;
}

}  // namespace scd40
