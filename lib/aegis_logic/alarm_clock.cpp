// alarm_clock.cpp — описание модуля в alarm_clock.h

#include "alarm_clock.h"

namespace alarm_clock {

Rule parse(const char* time, const char* days) {
    Rule r;
    if (time == nullptr) return r;
    int h = 0, m = 0, d = 0;
    const char* p = time;
    while (*p == ' ') ++p;
    while (*p >= '0' && *p <= '9' && d < 2) { h = h * 10 + (*p++ - '0'); ++d; }
    if (d == 0 || *p != ':' || h > 23) return r;
    ++p;
    d = 0;
    while (*p >= '0' && *p <= '9' && d < 2) { m = m * 10 + (*p++ - '0'); ++d; }
    while (*p == ' ') ++p;
    if (d != 2 || m > 59 || *p != '\0') return r;

    uint8_t mask = 0;
    if (days == nullptr || *days == '\0') {
        mask = 0x7F;  // каждый день
    } else {
        for (const char* q = days; *q; ++q) {
            if (*q >= '1' && *q <= '7') {
                mask |= static_cast<uint8_t>(1u << (*q - '1'));
            } else if (*q != ' ' && *q != ',') {
                return r;  // мусор в днях — будильник выключен, чтобы не звонил когда не ждут
            }
        }
        if (mask == 0) return r;
    }
    r.enabled = true;
    r.minute = static_cast<uint16_t>(h * 60 + m);
    r.daysMask = mask;
    return r;
}

bool shouldRing(const Rule& r, int tmWday, uint16_t minuteOfDay) {
    if (!r.enabled || minuteOfDay != r.minute || tmWday < 0 || tmWday > 6) return false;
    const int bit = tmWday == 0 ? 6 : tmWday - 1;  // воскресенье — последний бит
    return (r.daysMask >> bit) & 1;
}

int ramp(int from, int to, uint32_t elapsedMs) {
    if (elapsedMs >= RAMP_MS) return to;
    return from + static_cast<int>(static_cast<int64_t>(to - from) * elapsedMs / RAMP_MS);
}

}  // namespace alarm_clock
