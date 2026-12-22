// request_budget.cpp — описание модуля в request_budget.h

#include "request_budget.h"

namespace request_budget {

uint32_t backoffMs(uint32_t fails) {
    uint32_t ms = BACKOFF_FIRST_MS;
    for (uint32_t i = 1; i < fails && ms < BACKOFF_MAX_MS; ++i) ms *= 2;
    return ms < BACKOFF_MAX_MS ? ms : BACKOFF_MAX_MS;
}

bool refusedByServer(int code) { return code == 401 || code == 402 || code == 403 || code == 429; }

uint32_t nextDelayMs(uint32_t periodMs, uint32_t fails, int httpCode) {
    if (fails == 0) return periodMs;
    const uint32_t pause = backoffMs(fails);
    if (refusedByServer(httpCode) && pause < periodMs) return periodMs;
    return pause;
}

void Counter::roll(uint32_t today) {
    if (today == 0 || today == dayKey) return;
    if (dayKey != 0) {
        day = 0;
        if (today / 100 != dayKey / 100) month = 0;
    }
    dayKey = today;
}

void Counter::add(uint32_t today) {
    roll(today);
    ++day;
    ++month;
}

}  // namespace request_budget
