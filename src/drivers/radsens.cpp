// radsens.cpp — описание модуля в radsens.h

#include "radsens.h"

#include <Arduino.h>
#include <CG_RadSens.h>

namespace radsens {

static CG_RadSens sensor(RS_DEFAULT_I2C_ADDRESS);
static bool started = false;
static uint32_t lastTotal = 0;  // библиотека копит импульсы в сумму, мы берём разницу

// Ожидаемый идентификатор чипа RadSens.
static constexpr uint8_t CHIP_ID = 0x7D;

bool begin() {
    if (!sensor.init()) {
        Serial.println("RadSens: не отвечает");
        return false;
    }
    const uint8_t id = sensor.getChipId();
    if (id != CHIP_ID) {
        Serial.printf("RadSens: странный идентификатор 0x%02X (ждали 0x%02X)\n", id, CHIP_ID);
        return false;
    }
    Serial.printf("RadSens: чип 0x%02X, прошивка %u, чувствительность %u имп/мкР\n",
                  id, sensor.getFirmwareVersion(), sensor.getSensitivity());
    // Импульсы, накопленные до этого момента, — не «с прошлого чтения».
    lastTotal = sensor.getNumberOfPulses();
    started = true;
    return true;
}

bool read(Data& out) {
    if (!started) {
        return false;
    }
    const float dyn = sensor.getRadIntensyDynamic();
    const float stat = sensor.getRadIntensyStatic();
    // 0 = ошибка чтения в библиотеке (см. «Почему так» в radsens.h).
    out.dynamicUrh = dyn > 0.0f ? dyn : NAN;
    out.staticUrh = stat > 0.0f ? stat : NAN;
    const uint32_t total = sensor.getNumberOfPulses();
    // Сумма только растёт (при ошибке I2C библиотека её не меняет), но если
    // она всё же сбросится, беззнаковое вычитание дало бы ~4 млрд импульсов.
    out.pulses = total >= lastTotal ? total - lastTotal : 0;
    lastTotal = total;
    return !isnan(out.dynamicUrh);
}

}  // namespace radsens
