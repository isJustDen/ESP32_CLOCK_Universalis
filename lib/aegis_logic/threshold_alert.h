// =============================================================================
//  threshold_alert — тревога по порогу с задержкой и гистерезисом
// =============================================================================
//  Что делает:
//    Следит за одним показанием (CO₂, PM2.5 и т. п.) и сообщает:
//      Started — значение выше порога «включения» держится holdMs подряд;
//      Cleared — значение ниже порога «отбоя» держится holdMs подряд.
//
//  Почему так:
//    - Задержка (по умолчанию 5 минут): короткий выдох на датчик или
//      открытая на минуту дверь не должны слать сообщение в Telegram.
//    - Гистерезис — порог отбоя ниже порога включения (CO₂: тревога
//      выше 1200, отбой ниже 1000). Иначе при значении около порога
//      тревога включалась бы и выключалась каждые 5 минут.
//    - Время передаётся снаружи (nowMs) — для тестов на компьютере.
//    - Для радиации отдельная логика (radiation_alarm): там порог зависит
//      от собственного фона.
//
//  С чем связан:
//    core/sensor_task (CO₂ и PM2.5), core/alerts (отправка сообщений).
//
//  Как проверить:
//    test/test_threshold_alert.
// =============================================================================
#pragma once

#include <math.h>
#include <stdint.h>

namespace threshold_alert {

enum class Event { None, Started, Cleared };

class Alert {
public:
    // on — порог тревоги (выше — плохо), off — порог отбоя (off < on).
    Alert(float on, float off, uint32_t holdMs = 5UL * 60UL * 1000UL)
        : on_(on), off_(off), holdMs_(holdMs) {}

    // value = NAN (датчика нет) таймеры не двигает и состояние не меняет.
    Event update(uint32_t nowMs, float value);

    bool active() const { return active_; }

    // Сменить пороги на ходу (настройки co2warn, pmwarn). Идущая тревога
    // не сбрасывается: отбой придёт по новому порогу off.
    void setThresholds(float on, float off) {
        on_ = on;
        off_ = off;
    }

private:
    float on_;
    float off_;
    uint32_t holdMs_;
    bool active_ = false;
    bool pending_ = false;      // значение уже «на другой стороне», идёт отсчёт
    uint32_t pendingSinceMs_ = 0;
};

}  // namespace threshold_alert
