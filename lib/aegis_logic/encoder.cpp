// encoder.cpp — описание модуля в encoder.h

#include "encoder.h"

namespace encoder {

// Таблица переходов: индекс = (прошлое состояние << 2) | новое.
// +1 — шаг по часовой, -1 — против, 0 — нет движения или невозможный скачок.
// Состояние = (A << 1) | B, где 1 = контакт замкнут.
static const int8_t TRANSITIONS[16] = {
    //  новое: 00  01  10  11
    /* 00 */    0, +1, -1,  0,
    /* 01 */   -1,  0,  0, +1,
    /* 10 */   +1,  0,  0, -1,
    /* 11 */    0, -1, +1,  0,
};

int Decoder::update(bool a, bool b) {
    const uint8_t cur = static_cast<uint8_t>((a ? 2 : 0) | (b ? 1 : 0));
    if (!started_) {
        started_ = true;
        prev_ = cur;
        return 0;
    }
    if (cur == prev_) {
        return 0;
    }

    acc_ = static_cast<int8_t>(acc_ + TRANSITIONS[(prev_ << 2) | cur]);
    prev_ = cur;

    // Ждём покоя (оба контакта разомкнуты) — там стоит каждый щелчок EC11.
    if (cur != 0) {
        return 0;
    }
    int step = 0;
    if (acc_ >= 2) {
        step = 1;
    } else if (acc_ <= -2) {
        step = -1;
    }
    acc_ = 0;
    return reverse_ ? -step : step;
}

Button::Event Button::update(uint32_t nowMs, bool pressed) {
    if (pressed != raw_) {
        raw_ = pressed;
        rawSinceMs_ = nowMs;  // контакт дёрнулся — ждём, пока успокоится
    }

    Event event = Event::None;
    if (raw_ != stable_ && nowMs - rawSinceMs_ >= debounceMs_) {
        stable_ = raw_;
        if (stable_) {
            pressedAtMs_ = nowMs;
            longSent_ = false;
        } else if (!longSent_) {
            event = Event::Click;  // отпустили до долгого нажатия
        }
    }

    if (stable_ && !longSent_ && nowMs - pressedAtMs_ >= longPressMs_) {
        longSent_ = true;
        event = Event::LongPress;  // сообщаем сразу, не дожидаясь отпускания
    }
    return event;
}

bool Switch::update(uint32_t nowMs, bool on) {
    if (!started_) {
        started_ = true;
        stable_ = raw_ = on;
        rawSinceMs_ = nowMs;
        return true;
    }
    if (on != raw_) {
        raw_ = on;
        rawSinceMs_ = nowMs;
    }
    if (raw_ != stable_ && nowMs - rawSinceMs_ >= debounceMs_) {
        stable_ = raw_;
        return true;
    }
    return false;
}

}  // namespace encoder
