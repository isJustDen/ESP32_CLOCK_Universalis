// clock_drift.cpp — описание модуля в clock_drift.h

#include "clock_drift.h"

namespace clock_drift {

static constexpr int64_t DAY = 86400;
static constexpr int64_t MIN_INTERVAL = 6 * 3600;  // меньше — ошибка в 1 с слишком велика

Step step(int64_t rtcUnix, int64_t ntpUnix, int64_t refUnix) {
    Step s;
    const int64_t delta = rtcUnix - ntpUnix;
    const int64_t interval = ntpUnix - refUnix;
    const bool known = refUnix > 0 && interval > 0;
    if (!known) {
        s.write = true;  // начинаем отсчёт заново
        return s;
    }
    const bool farOff = delta >= 2 || delta <= -2;
    if (interval >= DAY || farOff) {
        s.write = true;
        if (interval >= MIN_INTERVAL) {
            s.driftSPerDay = static_cast<float>(delta) * DAY / static_cast<float>(interval);
        }
    }
    return s;
}

}  // namespace clock_drift
