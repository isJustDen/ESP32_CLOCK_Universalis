// =============================================================================
//  airing — «можно закрывать окно» после проветривания
// =============================================================================
//  Что делает:
//    Замечает, что начали проветривать (CO₂ за 5 минут упал на 150 ppm и
//    больше, или температура упала на 1,5 °C), и подсказывает, когда
//    закрыть окно: CO₂ ниже 600 ppm или комната остыла на 2 °C.
//    Зимой это бережёт тепло: окно не забывают открытым.
//
//  Почему так:
//    Точки берём раз в минуту и сравниваем с тем, что было 5 минут назад:
//    одиночные скачки датчика не считаются проветриванием.
//    После подсказки 30 минут тишины, чтобы не повторять.
//    Через час проветривание считается законченным и без подсказки.
//
//  С чем связан:
//    core/sensor_task (CO₂ и температура от SCD40, сообщение в Telegram).
//
//  Как проверить:
//    pio test -e native -f test_airing
// =============================================================================
#pragma once

#include <math.h>
#include <stdint.h>

namespace airing {

enum class Event { None, Started, CanClose };

class Watch {
public:
    // Вызывать часто (раз в секунду). NAN пропускается.
    Event update(uint32_t nowMs, float co2Ppm, float tempC);

    bool active() const { return active_; }
    // Насколько остыла комната с начала проветривания, °C.
    float tempDrop() const { return tempDrop_; }

private:
    static constexpr int N = 6;  // 6 точек раз в минуту: сейчас и 5 минут назад
    float co2_[N] = {NAN, NAN, NAN, NAN, NAN, NAN};
    float temp_[N] = {NAN, NAN, NAN, NAN, NAN, NAN};
    int count_ = 0;
    uint32_t lastSampleMs_ = 0;
    bool sampled_ = false;
    bool active_ = false;
    uint32_t startMs_ = 0;
    float startTemp_ = NAN;
    float tempDrop_ = 0;
    uint32_t quietUntilMs_ = 0;
    bool quiet_ = false;
};

}  // namespace airing
