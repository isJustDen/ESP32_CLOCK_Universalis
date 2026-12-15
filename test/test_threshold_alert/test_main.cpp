// =============================================================================
//  Тесты тревоги по порогу (lib/aegis_logic/threshold_alert)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_threshold_alert
//  Запуск на плате:       pio test -e aegisdesk -f test_threshold_alert
//  Пример — CO₂: тревога выше 1200 ppm, отбой ниже 1000, задержка 5 минут.
// =============================================================================

#include <unity.h>

#include "threshold_alert.h"

using namespace threshold_alert;

void setUp() {}
void tearDown() {}

static constexpr uint32_t SEC = 1000;
static constexpr uint32_t MIN = 60 * SEC;

// Подаёт значение раз в секунду durationMs, возвращает первое событие.
static Event feed(Alert& a, uint32_t& now, uint32_t durationMs, float value) {
    Event first = Event::None;
    for (uint32_t t = 0; t < durationMs; t += SEC) {
        const Event e = a.update(now, value);
        if (first == Event::None) first = e;
        now += SEC;
    }
    return first;
}

static void test_short_peak_ignored() {
    Alert a(1200, 1000);
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 4 * MIN, 1500));
    TEST_ASSERT_FALSE(a.active());
}

static void test_long_high_starts() {
    Alert a(1200, 1000);
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(Event::Started, feed(a, now, 6 * MIN, 1500));
    TEST_ASSERT_TRUE(a.active());
}

static void test_hysteresis() {
    // После тревоги 1100 (ниже 1200, но выше 1000) — отбоя нет.
    Alert a(1200, 1000);
    uint32_t now = 0;
    feed(a, now, 6 * MIN, 1500);
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 20 * MIN, 1100));
    TEST_ASSERT_TRUE(a.active());
    TEST_ASSERT_EQUAL(Event::Cleared, feed(a, now, 6 * MIN, 900));
    TEST_ASSERT_FALSE(a.active());
}

static void test_dip_restarts() {
    Alert a(1200, 1000);
    uint32_t now = 0;
    feed(a, now, 4 * MIN, 1500);
    feed(a, now, 1 * SEC, 1100);  // на секунду ниже порога
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 4 * MIN, 1500));
}

static void test_nan_ignored() {
    Alert a(35, 25);
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 10 * MIN, NAN));
    TEST_ASSERT_FALSE(a.active());
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_short_peak_ignored);
    RUN_TEST(test_long_high_starts);
    RUN_TEST(test_hysteresis);
    RUN_TEST(test_dip_restarts);
    RUN_TEST(test_nan_ignored);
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
