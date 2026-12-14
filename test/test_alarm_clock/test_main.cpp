// =============================================================================
//  Тесты будильника (lib/aegis_logic/alarm_clock)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_alarm_clock
//  Запуск на плате:       pio test -e aegisdesk -f test_alarm_clock
// =============================================================================

#include <unity.h>

#include "alarm_clock.h"
#include "clock_drift.h"

using namespace alarm_clock;

void setUp() {}
void tearDown() {}

static void test_parse() {
    Rule r = parse("7:00", "12345");
    TEST_ASSERT_TRUE(r.enabled);
    TEST_ASSERT_EQUAL(7 * 60, r.minute);
    TEST_ASSERT_EQUAL_HEX8(0x1F, r.daysMask);
    TEST_ASSERT_EQUAL_HEX8(0x7F, parse("06:45", "").daysMask);  // пусто — каждый день
    TEST_ASSERT_FALSE(parse("", "").enabled);
    TEST_ASSERT_FALSE(parse("7", "").enabled);
    TEST_ASSERT_FALSE(parse("24:00", "").enabled);
    TEST_ASSERT_FALSE(parse("7:00", "89").enabled);
}

static void test_should_ring() {
    const Rule r = parse("7:00", "12345");  // будни
    TEST_ASSERT_TRUE(shouldRing(r, 1, 7 * 60));    // понедельник
    TEST_ASSERT_TRUE(shouldRing(r, 5, 7 * 60));    // пятница
    TEST_ASSERT_FALSE(shouldRing(r, 6, 7 * 60));   // суббота
    TEST_ASSERT_FALSE(shouldRing(r, 0, 7 * 60));   // воскресенье
    TEST_ASSERT_FALSE(shouldRing(r, 1, 7 * 60 + 1));
    const Rule sun = parse("9:30", "7");
    TEST_ASSERT_TRUE(shouldRing(sun, 0, 9 * 60 + 30));
}

static void test_ramp() {
    TEST_ASSERT_EQUAL(1, ramp(1, 15, 0));
    TEST_ASSERT_EQUAL(8, ramp(1, 15, RAMP_MS / 2));
    TEST_ASSERT_EQUAL(15, ramp(1, 15, RAMP_MS));
    TEST_ASSERT_EQUAL(15, ramp(1, 15, RAMP_MS * 3));
}

// --- Уход DS3231 (lib/aegis_logic/clock_drift) ---
static void test_drift_first_sync_writes() {
    const clock_drift::Step s = clock_drift::step(1800000000, 1800000000, 0);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_TRUE(isnan(s.driftSPerDay));
}

static void test_drift_hourly_no_write() {
    // Через час разница 0 — не трогаем, копим время для измерения.
    const clock_drift::Step s = clock_drift::step(1800003600, 1800003600, 1800000000);
    TEST_ASSERT_FALSE(s.write);
}

static void test_drift_after_day() {
    // Сутки, DS3231 спешит на 1 с.
    const clock_drift::Step s = clock_drift::step(1800086401, 1800086400, 1800000000);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, s.driftSPerDay);
}

static void test_drift_far_off() {
    // 12 часов, отстаёт на 3 с: переписать и посчитать -6 с/сутки.
    const clock_drift::Step s = clock_drift::step(1800043197, 1800043200, 1800000000);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -6.0f, s.driftSPerDay);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_should_ring);
    RUN_TEST(test_ramp);
    RUN_TEST(test_drift_first_sync_writes);
    RUN_TEST(test_drift_hourly_no_write);
    RUN_TEST(test_drift_after_day);
    RUN_TEST(test_drift_far_off);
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
