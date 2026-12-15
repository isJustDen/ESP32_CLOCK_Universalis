// =============================================================================
//  presence — «нет дома»: заметить, что в пустой комнате кто-то появился
// =============================================================================
//  Что делает:
//    Следит за CO₂. Человек выдыхает CO₂: в закрытой комнате за 10–20 минут
//    он растёт на сотни ppm. Если CO₂ поднялся на risePpm выше минимума
//    последних 30 минут — update() вернёт true (кто-то пришёл).
//    Повтор не раньше, чем через cooldownMs (2 часа).
//
//  Почему так:
//    - Без камеры и датчика движения: SCD40 уже стоит.
//    - Минимум за 30 минут хранится шестью корзинами по 5 минут: памяти
//      30 байт, а медленный дрейф (погода, вентиляция) не срабатывает.
//    - Чистая логика без Arduino — проверяется тестами на ПК.
//
//  С чем связан:
//    core/sensor_task (вызывает в режиме «нет дома»), test/test_presence.
//
//  Как проверить:
//    pio test -e native -f test_presence
// =============================================================================
#pragma once

#include <math.h>
#include <stdint.h>

namespace presence {

class Watch {
public:
    explicit Watch(float risePpm = 150.0f, uint32_t cooldownMs = 2UL * 3600UL * 1000UL)
        : rise_(risePpm), cooldownMs_(cooldownMs) {}

    // Начать заново (включили «нет дома»): старые значения забываются.
    void reset();

    // Новое значение CO₂ (NAN — датчика нет, пропускаем). true — CO₂
    // вырос: похоже, в комнате кто-то есть.
    bool update(uint32_t nowMs, float co2Ppm);

    // Насколько вырос CO₂ над минимумом (для текста сообщения).
    float lastRise() const { return lastRise_; }

private:
    static constexpr int BUCKETS = 6;
    static constexpr uint32_t BUCKET_MS = 5UL * 60UL * 1000UL;
    float rise_;
    uint32_t cooldownMs_;
    float minOf_[BUCKETS] = {NAN, NAN, NAN, NAN, NAN, NAN};
    int current_ = 0;
    uint32_t bucketStartMs_ = 0;
    bool started_ = false;
    bool fired_ = false;
    uint32_t firedAtMs_ = 0;
    float lastRise_ = 0.0f;
};

}  // namespace presence
