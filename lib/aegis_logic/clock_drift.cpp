// clock_drift.cpp — описание модуля в clock_drift.h

#include "clock_drift.h"

namespace clock_drift {

static constexpr int64_t DAY = 86400;
static constexpr int64_t FULL_INTERVAL = 7 * DAY;  // замер за неделю — точный
static constexpr int64_t MIN_INTERVAL = 6 * 3600;  // меньше — не считаем совсем
static constexpr int64_t FAR_OFF_MS = 2000;

Step step(int64_t deltaMs, int64_t ntpUnix, int64_t refUnix) {
    Step s;
    const int64_t interval = ntpUnix - refUnix;
    if (refUnix <= 0 || interval <= 0) {
        s.write = true;  // начинаем отсчёт заново
        return s;
    }
    const bool farOff = deltaMs >= FAR_OFF_MS || deltaMs <= -FAR_OFF_MS;
    if (interval >= FULL_INTERVAL || farOff) {
        s.write = true;
        if (interval >= MIN_INTERVAL) {
            s.driftSPerDay = static_cast<float>(static_cast<double>(deltaMs) / 1000.0 * DAY / interval);
            s.rough = interval < FULL_INTERVAL;
        }
    }
    return s;
}

}  // namespace clock_drift
