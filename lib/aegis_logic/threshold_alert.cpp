// threshold_alert.cpp — описание модуля в threshold_alert.h

#include "threshold_alert.h"

namespace threshold_alert {

Event Alert::update(uint32_t nowMs, float value) {
    if (isnan(value)) {
        return Event::None;
    }
    // Тревоги нет: ждём значение выше on. Тревога есть: ждём ниже off.
    const bool crossing = active_ ? (value < off_) : (value > on_);
    if (!crossing) {
        pending_ = false;  // вернулось — отсчёт сначала
        return Event::None;
    }
    if (!pending_) {
        pending_ = true;
        pendingSinceMs_ = nowMs;
        return Event::None;
    }
    if (nowMs - pendingSinceMs_ < holdMs_) {
        return Event::None;
    }
    active_ = !active_;
    pending_ = false;
    return active_ ? Event::Started : Event::Cleared;
}

}  // namespace threshold_alert
