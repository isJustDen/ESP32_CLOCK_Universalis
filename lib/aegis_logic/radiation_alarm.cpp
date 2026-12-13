// radiation_alarm.cpp — описание модуля в radiation_alarm.h

#include "radiation_alarm.h"

namespace radiation {

float Alarm::threshold(float baselineUrh) const {
    if (isnan(baselineUrh) || baselineUrh <= 0.0f) {
        return cfg_.minThreshold;
    }
    float relative = baselineUrh * cfg_.baselineFactor;
    return relative > cfg_.minThreshold ? relative : cfg_.minThreshold;
}

Event Alarm::update(uint32_t nowMs, float dynamicUrh, float baselineUrh) {
    if (isnan(dynamicUrh)) {
        return Event::None;  // нет данных — ничего не решаем
    }

    const bool above = dynamicUrh > threshold(baselineUrh);
    // «Другая сторона»: для спокойного состояния это «выше порога»,
    // для тревоги — «не выше порога».
    const bool onOtherSide = active_ ? !above : above;

    if (!onOtherSide) {
        crossing_ = false;  // вернулись на свою сторону — отсчёт сначала
        return Event::None;
    }

    if (!crossing_) {
        crossing_ = true;   // только что перешли порог — запускаем отсчёт
        crossingSinceMs_ = nowMs;
        return Event::None;
    }

    // Беззнаковое вычитание правильно работает и через переполнение millis().
    if (nowMs - crossingSinceMs_ < cfg_.holdMs) {
        return Event::None;
    }

    // Продержались на другой стороне holdMs — меняем состояние.
    active_ = !active_;
    crossing_ = false;
    return active_ ? Event::AlarmStarted : Event::AlarmCleared;
}

}  // namespace radiation
