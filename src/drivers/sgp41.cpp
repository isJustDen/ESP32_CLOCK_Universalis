// sgp41.cpp — описание модуля в sgp41.h

#include "sgp41.h"

#include <Arduino.h>
#include <NOxGasIndexAlgorithm.h>
#include <SensirionI2CSgp41.h>
#include <VOCGasIndexAlgorithm.h>
#include <Wire.h>

namespace sgp41 {

static SensirionI2CSgp41 sensor;
static VOCGasIndexAlgorithm vocAlgorithm;
static NOxGasIndexAlgorithm noxAlgorithm;
static bool started = false;
static uint8_t conditioningLeft = 10;  // секунд кондиционирования NOx

// «Нет компенсации»: 50 % и 25 °C в единицах датчика.
static constexpr uint16_t DEFAULT_RH_TICKS = 0x8000;
static constexpr uint16_t DEFAULT_T_TICKS = 0x6666;

// Перевод в единицы датчика (формулы из datasheet SGP41).
static uint16_t humidityToTicks(float rh) {
    if (isnan(rh)) return DEFAULT_RH_TICKS;
    if (rh < 0) rh = 0;
    if (rh > 100) rh = 100;
    return static_cast<uint16_t>(rh * 65535.0f / 100.0f);
}

static uint16_t temperatureToTicks(float t) {
    if (isnan(t)) return DEFAULT_T_TICKS;
    if (t < -45) t = -45;
    if (t > 130) t = 130;
    return static_cast<uint16_t>((t + 45.0f) * 65535.0f / 175.0f);
}

bool begin() {
    sensor.begin(Wire);

    uint16_t serial[3] = {0, 0, 0};
    uint16_t err = sensor.getSerialNumber(serial);
    if (err != 0) {
        Serial.printf("SGP41: не отвечает (ошибка %u)\n", err);
        return false;
    }

    // Самотест: проверка нагревателя и чувствительного слоя, около 320 мс.
    uint16_t testResult = 0;
    err = sensor.executeSelfTest(testResult);
    if (err != 0 || (testResult & 0x0F) != 0) {
        Serial.printf("SGP41: самотест не пройден (ошибка %u, результат 0x%04X)\n", err, testResult);
        return false;
    }
    Serial.printf("SGP41: самотест пройден, серийный номер %04X%04X%04X\n",
                  serial[0], serial[1], serial[2]);
    conditioningLeft = 10;
    started = true;
    return true;
}

bool update(float tempC, float humidityPct, Data& out) {
    if (!started) {
        return false;
    }
    const uint16_t rhTicks = humidityToTicks(humidityPct);
    const uint16_t tTicks = temperatureToTicks(tempC);
    uint16_t srawVoc = 0;
    uint16_t srawNox = 0;

    if (conditioningLeft > 0) {
        --conditioningLeft;
        if (sensor.executeConditioning(rhTicks, tTicks, srawVoc) != 0) {
            return false;
        }
        out.vocIndex = NAN;
        out.noxIndex = NAN;
        return true;
    }

    if (sensor.measureRawSignals(rhTicks, tTicks, srawVoc, srawNox) != 0) {
        return false;
    }
    const int32_t voc = vocAlgorithm.process(srawVoc);
    const int32_t nox = noxAlgorithm.process(srawNox);
    // 0 — алгоритм ещё осваивается, это не «идеально чистый воздух».
    out.vocIndex = voc > 0 ? static_cast<float>(voc) : NAN;
    out.noxIndex = nox > 0 ? static_cast<float>(nox) : NAN;
    return true;
}

}  // namespace sgp41
