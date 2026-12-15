// login_guard.cpp — описание модуля в login_guard.h

#include "login_guard.h"

namespace login_guard {

// Разность millis() без знака: правильно и после переполнения (49 суток).
bool Guard::locked(uint32_t nowMs) const {
    return lockActive_ && nowMs - lockStartMs_ < LOCK_MS;
}

uint32_t Guard::secondsLeft(uint32_t nowMs) const {
    if (!locked(nowMs)) return 0;
    return (LOCK_MS - (nowMs - lockStartMs_) + 999) / 1000;
}

bool Guard::fail(uint32_t nowMs) {
    if (locked(nowMs)) return false;
    lockActive_ = false;
    if (++fails_ >= LIMIT) {
        fails_ = 0;
        lockActive_ = true;
        lockStartMs_ = nowMs;
        return true;
    }
    return false;
}

void Guard::success() {
    fails_ = 0;
    lockActive_ = false;
}

}  // namespace login_guard
