// =============================================================================
//  encoder — разбор сигналов энкодера и кнопки (без Arduino)
// =============================================================================
//  Что делает:
//    Decoder: по двум контактам энкодера (фазы A и B) понимает, на сколько
//             щелчков и в какую сторону повернули ручку.
//    Button:  убирает дребезг контакта кнопки и отличает короткое нажатие
//             (Click) от долгого (LongPress, по умолчанию 0,8 с).
//    Switch:  убирает дребезг тумблера, сообщает новое положение.
//
//  Почему так:
//    - Энкодер подключён к расширителю PCF8574, а не к ножкам ESP32, поэтому
//      прерываний нет: задача ввода читает PCF8574 каждые 2 мс и отдаёт
//      сюда состояние контактов. Логика отдельно от I2C, её проверяют тесты.
//    - Фазы A/B меняются по коду Грея: 00 -> 01 -> 11 -> 10 -> 00 (по часовой).
//      Таблица переходов отбрасывает «невозможные» скачки (обе фазы сразу) —
//      это дребезг или пропущенное чтение.
//    - Энкодер EC11 на щелчок проходит полный цикл из 4 переходов и стоит
//      в положении «оба контакта разомкнуты». Щелчок засчитываем, когда ручка
//      вернулась в это положение и набралось хотя бы 2 перехода в одну
//      сторону. Так один пропущенный переход не теряет щелчок.
//    - Время передаётся снаружи (nowMs) — для тестов на компьютере.
//
//  С чем связан:
//    src/core/input_task.cpp — читает PCF8574 и вызывает update().
//    Ножки: pins::expander::ENC_A, ENC_B, ENC_SW, SW_CAM, SW_MIC.
//
//  Как проверить:
//    test/test_encoder. На железе: крутить ручку, смотреть счётчик на экране
//    «Датчики». Если направление обратное — reverse = true в Decoder.
// =============================================================================
#pragma once

#include <stdint.h>

namespace encoder {

class Decoder {
public:
    // reverse = true меняет направление (если A и B перепутаны при пайке).
    explicit Decoder(bool reverse = false) : reverse_(reverse) {}

    // a, b: true = контакт замкнут (на PCF8574 читается 0).
    // Возвращает щелчки за этот вызов: +1 по часовой, -1 против, 0 — нет.
    int update(bool a, bool b);

private:
    bool reverse_;
    bool started_ = false;
    uint8_t prev_ = 0;   // прошлое состояние: бит1 = A, бит0 = B
    int8_t acc_ = 0;     // сумма переходов с момента выхода из покоя
};

class Button {
public:
    enum class Event { None, Click, LongPress };

    explicit Button(uint32_t debounceMs = 20, uint32_t longPressMs = 800)
        : debounceMs_(debounceMs), longPressMs_(longPressMs) {}

    // pressed: true = кнопка нажата прямо сейчас (сырое чтение).
    Event update(uint32_t nowMs, bool pressed);

    // Состояние после подавления дребезга.
    bool pressed() const { return stable_; }

private:
    uint32_t debounceMs_;
    uint32_t longPressMs_;
    bool stable_ = false;       // состояние после подавления дребезга
    bool raw_ = false;          // последнее сырое значение
    uint32_t rawSinceMs_ = 0;   // с какого момента сырое значение не меняется
    uint32_t pressedAtMs_ = 0;  // когда нажали (после дребезга)
    bool longSent_ = false;     // LongPress уже отправлен для этого нажатия
};

class Switch {
public:
    explicit Switch(uint32_t debounceMs = 30) : debounceMs_(debounceMs) {}

    // on: сырое положение. Возвращает true, если положение сменилось
    // (после подавления дребезга). Первый вызов задаёт начальное положение
    // и возвращает true, чтобы программа узнала, где стоит тумблер.
    bool update(uint32_t nowMs, bool on);

    bool on() const { return stable_; }

private:
    uint32_t debounceMs_;
    bool started_ = false;
    bool stable_ = false;
    bool raw_ = false;
    uint32_t rawSinceMs_ = 0;
};

}  // namespace encoder
