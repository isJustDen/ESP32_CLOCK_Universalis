// airing.cpp — описание модуля в airing.h

#include "airing.h"

namespace airing {

static constexpr float CO2_DROP = 150.0f;    // ppm за 5 минут — открыли окно
static constexpr float TEMP_DROP = 1.5f;     // °C за 5 минут — открыли окно
static constexpr float CO2_FRESH = 600.0f;   // ppm — воздух свежий
static constexpr float TEMP_ENOUGH = 2.0f;   // °C — комната остыла достаточно
static constexpr uint32_t MAX_MS = 60UL * 60UL * 1000UL;
static constexpr uint32_t QUIET_MS = 30UL * 60UL * 1000UL;

Event Watch::update(uint32_t nowMs, float co2Ppm, float tempC) {
    if (sampled_ && nowMs - lastSampleMs_ < 60000UL) return Event::None;
    sampled_ = true;
    lastSampleMs_ = nowMs;
    for (int i = N - 1; i > 0; --i) {
        co2_[i] = co2_[i - 1];
        temp_[i] = temp_[i - 1];
    }
    co2_[0] = co2Ppm;
    temp_[0] = tempC;
    if (count_ < N) ++count_;

    if (quiet_ && static_cast<int32_t>(nowMs - quietUntilMs_) < 0) return Event::None;
    quiet_ = false;

    if (active_) {
        if (!isnan(tempC) && !isnan(startTemp_)) tempDrop_ = startTemp_ - tempC;
        const bool fresh = !isnan(co2Ppm) && co2Ppm < CO2_FRESH;
        const bool cold = tempDrop_ >= TEMP_ENOUGH;
        if (fresh || cold) {
            active_ = false;
            quiet_ = true;
            quietUntilMs_ = nowMs + QUIET_MS;
            return Event::CanClose;
        }
        if (nowMs - startMs_ >= MAX_MS) active_ = false;  // закончили без подсказки
        return Event::None;
    }

    if (count_ < N) return Event::None;
    const float co2Old = co2_[N - 1];
    const float tempOld = temp_[N - 1];
    const bool co2Fell = !isnan(co2Ppm) && !isnan(co2Old) && co2Old - co2Ppm >= CO2_DROP;
    const bool tempFell = !isnan(tempC) && !isnan(tempOld) && tempOld - tempC >= TEMP_DROP;
    if (co2Fell || tempFell) {
        active_ = true;
        startMs_ = nowMs;
        startTemp_ = tempOld;
        tempDrop_ = isnan(tempC) || isnan(tempOld) ? 0 : tempOld - tempC;
        return Event::Started;
    }
    return Event::None;
}

}  // namespace airing
