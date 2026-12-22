// login_guard.cpp — описание модуля в login_guard.h

#include "login_guard.h"

#include <string.h>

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

uint32_t Table::secondsLeft(uint32_t ip, uint32_t nowMs) const {
    for (const Slot& s : slots_) {
        if (s.used && s.ip == ip) return s.guard.secondsLeft(nowMs);
    }
    return 0;
}

bool Table::fail(uint32_t ip, uint32_t nowMs) {
    Slot* target = nullptr;
    for (Slot& s : slots_) {
        if (s.used && s.ip == ip) {
            target = &s;
            break;
        }
    }
    if (target == nullptr) {
        // Свободная ячейка, иначе самая старая: сперва среди незаблокированных.
        bool targetLocked = false;
        for (Slot& s : slots_) {
            if (!s.used) {
                target = &s;
                break;
            }
            const bool locked = s.guard.locked(nowMs);
            const bool older = target != nullptr && nowMs - s.lastFailMs > nowMs - target->lastFailMs;
            if (target == nullptr || (targetLocked && !locked) || (targetLocked == locked && older)) {
                target = &s;
                targetLocked = locked;
            }
        }
        *target = Slot{};
        target->used = true;
        target->ip = ip;
    }
    target->lastFailMs = nowMs;
    return target->guard.fail(nowMs);
}

void Table::success(uint32_t ip) {
    for (Slot& s : slots_) {
        if (s.used && s.ip == ip) s = Slot{};
    }
}

bool sameSecret(const char* a, const char* b) {
    const size_t la = strlen(a), lb = strlen(b);
    uint8_t diff = la == lb ? 0 : 1;
    for (size_t i = 0; i < la; ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ (lb > 0 ? b[i % lb] : 0));
    }
    return diff == 0;
}

}  // namespace login_guard
