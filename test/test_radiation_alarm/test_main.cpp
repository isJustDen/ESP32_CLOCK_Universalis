// =============================================================================
//  Тесты тревоги по радиации (lib/aegis_logic/radiation_alarm)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_radiation_alarm
//  Запуск на плате:       pio test -e aegisdesk -f test_radiation_alarm
//  Время «подаём руками»: шаг 1 секунда, как у RadSens.
// =============================================================================

#include <unity.h>

#include "radiation_alarm.h"

using namespace radiation;

void setUp() {}
void tearDown() {}

static constexpr uint32_t SEC = 1000;
static constexpr uint32_t MIN = 60 * SEC;

// Подаёт одно и то же значение каждую секунду в течение durationMs.
// Возвращает первое событие, отличное от None (или None).
static Event feed(Alarm& a, uint32_t& now, uint32_t durationMs, float value, float baseline) {
    Event first = Event::None;
    for (uint32_t t = 0; t < durationMs; t += SEC) {
        Event e = a.update(now, value, baseline);
        if (first == Event::None && e != Event::None) {
            first = e;
        }
        now += SEC;
    }
    return first;
}

static void test_threshold() {
    Alarm a;
    TEST_ASSERT_EQUAL_FLOAT(30.0f, a.threshold(NAN));   // фона ещё нет
    TEST_ASSERT_EQUAL_FLOAT(30.0f, a.threshold(12.0f)); // 2x12 = 24 < 30
    TEST_ASSERT_EQUAL_FLOAT(40.0f, a.threshold(20.0f)); // 2x20 = 40
}

static void test_short_spike_ignored() {
    // Всплеск 80 мкР/ч на 2 минуты — меньше 3 минут, тревоги нет.
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 10 * MIN, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 2 * MIN, 80.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_sustained_raises_alarm() {
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 1 * MIN, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::AlarmStarted, feed(a, now, 4 * MIN, 50.0f, 15.0f));
    TEST_ASSERT_TRUE(a.active());
}

static void test_clear_after_hold() {
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 4 * MIN, 50.0f, 15.0f);   // тревога
    TEST_ASSERT_TRUE(a.active());
    // Минута в норме — ещё рано давать отбой.
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 1 * MIN, 15.0f, 15.0f));
    TEST_ASSERT_TRUE(a.active());
    // Ещё 3 минуты в норме — отбой.
    TEST_ASSERT_EQUAL(Event::AlarmCleared, feed(a, now, 3 * MIN, 15.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_dip_restarts_countdown() {
    // 2 мин выше, 1 с ниже, 2 мин выше: подряд нет 3 минут — тревоги нет.
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 2 * MIN, 50.0f, 15.0f);
    feed(a, now, 1 * SEC, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 2 * MIN, 50.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_nan_does_not_trigger() {
    Alarm a;
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 10 * MIN, NAN, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_millis_overflow() {
    // Отсчёт начинается за 1 минуту до переполнения millis() (через 49 суток).
    Alarm a;
    uint32_t now = 0xFFFFFFFFu - MIN;
    TEST_ASSERT_EQUAL(Event::AlarmStarted, feed(a, now, 4 * MIN, 50.0f, 15.0f));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_threshold);
    RUN_TEST(test_short_spike_ignored);
    RUN_TEST(test_sustained_raises_alarm);
    RUN_TEST(test_clear_after_hold);
    RUN_TEST(test_dip_restarts_countdown);
    RUN_TEST(test_nan_does_not_trigger);
    RUN_TEST(test_millis_overflow);
    return UNITY_END();
}

#ifdef ARDUINO
#include <Arduino.h>
void setup() {
    delay(2000);
    runAll();
}
void loop() {}
#else
int main() {
    return runAll();
}
#endif
