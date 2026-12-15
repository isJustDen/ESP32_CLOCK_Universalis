// presence.cpp — описание модуля в presence.h

#include "presence.h"

namespace presence {

void Watch::reset() {
    for (float& m : minOf_) m = NAN;
    current_ = 0;
    started_ = false;
    fired_ = false;
    lastRise_ = 0.0f;
}

bool Watch::update(uint32_t nowMs, float co2Ppm) {
    if (isnan(co2Ppm)) return false;
    if (!started_) {
        started_ = true;
        bucketStartMs_ = nowMs;
    }
    // Прошло 5 минут — следующая корзина (старая, 30-минутной давности, стирается).
    while (nowMs - bucketStartMs_ >= BUCKET_MS) {
        bucketStartMs_ += BUCKET_MS;
        current_ = (current_ + 1) % BUCKETS;
        minOf_[current_] = NAN;
    }
    float& cur = minOf_[current_];
    if (isnan(cur) || co2Ppm < cur) cur = co2Ppm;

    float lowest = NAN;
    for (float m : minOf_) {
        if (!isnan(m) && (isnan(lowest) || m < lowest)) lowest = m;
    }
    if (isnan(lowest)) return false;
    lastRise_ = co2Ppm - lowest;
    if (lastRise_ < rise_) return false;
    if (fired_ && nowMs - firedAtMs_ < cooldownMs_) return false;
    fired_ = true;
    firedAtMs_ = nowMs;
    return true;
}

}  // namespace presence
