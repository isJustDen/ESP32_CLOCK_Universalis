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

namespace radiation {

void Baseline::add(float urh, uint32_t dtMs) {
    if (isnan(urh) || dtMs == 0) {
        return;
    }
    if (isnan(mean_)) {
        mean_ = urh;
        collectedMs_ = dtMs < windowMs_ ? dtMs : windowMs_;
        return;
    }
    // Пока данных меньше окна — обычное среднее (вес = доля нового куска
    // во всём набранном времени). Когда окно заполнено, вес = dt / окно.
    uint32_t total = collectedMs_ + dtMs;
    if (total > windowMs_ || total < collectedMs_) {  // второе — защита от переполнения
        total = windowMs_;
    }
    float weight = static_cast<float>(dtMs) / static_cast<float>(total);
    if (weight > 1.0f) {
        weight = 1.0f;
    }
    mean_ += (urh - mean_) * weight;
    collectedMs_ = total;
}

bool Baseline::restore(float mean, uint32_t collectedMs) {
    if (isnan(mean) || mean <= 0.0f || collectedMs == 0) {
        return false;
    }
    mean_ = mean;
    collectedMs_ = collectedMs < windowMs_ ? collectedMs : windowMs_;
    return true;
}

float Baseline::value() const {
    return collectedMs_ >= warmupMs_ ? mean_ : NAN;
}

TubeEvent TubeWatch::update(uint32_t nowMs, uint32_t pulses) {
    if (!started_) {
        started_ = true;
        lastPulseMs_ = nowMs;
    }
    if (pulses > 0) {
        lastPulseMs_ = nowMs;
        if (!ok_) {
            ok_ = true;
            return TubeEvent::Recovered;
        }
        return TubeEvent::None;
    }
    if (ok_ && nowMs - lastPulseMs_ >= silenceMs_) {  // вычитание переживает переполнение millis()
        ok_ = false;
        return TubeEvent::Failed;
    }
    return TubeEvent::None;
}

ModuleEvent ModuleWatch::update(uint32_t nowMs, bool detected, bool gotData) {
    if (gotData || (detected && !seen_)) {
        seen_ = true;
        lastGoodMs_ = nowMs;
        if (gotData && lost_) {
            lost_ = false;
            return ModuleEvent::Returned;
        }
        return ModuleEvent::None;
    }
    if (seen_ && !lost_ && nowMs - lastGoodMs_ >= lostMs_) {
        lost_ = true;
        return ModuleEvent::Lost;
    }
    return ModuleEvent::None;
}

}  // namespace radiation
