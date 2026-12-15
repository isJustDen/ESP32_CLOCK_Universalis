// Тесты presence::Watch — «нет дома»: рост CO₂ = кто-то пришёл.
// Запуск: pio test -e native -f test_presence

#include <math.h>
#include <unity.h>

#include "presence.h"

void setUp() {}
void tearDown() {}

static constexpr uint32_t MIN = 60UL * 1000UL;

static void test_flat_co2_no_alert() {
    presence::Watch w;
    for (uint32_t m = 0; m < 120; ++m) {
        TEST_ASSERT_FALSE(w.update(m * MIN, 450.0f + (m % 3)));
    }
}

static void test_rise_triggers_once() {
    presence::Watch w;
    for (uint32_t m = 0; m < 10; ++m) w.update(m * MIN, 450.0f);
    // Пришёл человек: +20 ppm в минуту.
    bool fired = false;
    int times = 0;
    for (uint32_t m = 10; m < 40; ++m) {
        if (w.update(m * MIN, 450.0f + (m - 10) * 20.0f)) {
            fired = true;
            ++times;
        }
    }
    TEST_ASSERT_TRUE(fired);
    TEST_ASSERT_EQUAL(1, times);  // повтор не раньше, чем через 2 часа
    TEST_ASSERT_TRUE(w.lastRise() >= 150.0f);
}

static void test_slow_drift_ignored() {
    presence::Watch w;
    // +3 ppm за 5 минут: за 30 минут лишь +18.
    for (uint32_t m = 0; m < 600; ++m) {
        TEST_ASSERT_FALSE(w.update(m * MIN, 450.0f + m * 0.6f));
    }
}

static void test_nan_and_reset() {
    presence::Watch w;
    TEST_ASSERT_FALSE(w.update(0, NAN));
    w.update(0, 450.0f);
    TEST_ASSERT_TRUE(w.update(5 * MIN, 700.0f));
    w.reset();
    TEST_ASSERT_FALSE(w.update(6 * MIN, 700.0f));  // после сброса минимум — с нуля
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_flat_co2_no_alert);
    RUN_TEST(test_rise_triggers_once);
    RUN_TEST(test_slow_drift_ignored);
    RUN_TEST(test_nan_and_reset);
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
