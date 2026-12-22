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
static constexpr int64_t REF = 1800000000;
static constexpr int64_t DAY_S = 86400;

static void test_drift_first_sync_writes() {
    const clock_drift::Step s = clock_drift::step(0, REF, 0);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_TRUE(isnan(s.driftSPerDay));
}

static void test_drift_waits_a_week() {
    TEST_ASSERT_FALSE(clock_drift::step(0, REF + 3600, REF).write);
    TEST_ASSERT_FALSE(clock_drift::step(700, REF + 6 * DAY_S, REF).write);
}

static void test_drift_after_week() {
    // Неделя, DS3231 спешит на 1,4 с: +0,2 с/сутки, замер точный.
    const clock_drift::Step s = clock_drift::step(1400, REF + 7 * DAY_S, REF);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_FALSE(s.rough);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, s.driftSPerDay);
}

static void test_drift_good_module_no_false_alarm() {
    // Исправный модуль, время записано в 0,9 с секунды (отстаёт на 0,9 с).
    // Через сутки — ни замера, ни тревоги; через неделю — далеко от порога.
    const clock_drift::Step day = clock_drift::step(-900, REF + DAY_S, REF);
    TEST_ASSERT_FALSE(day.write);
    TEST_ASSERT_TRUE(isnan(day.driftSPerDay));
    const clock_drift::Step week = clock_drift::step(-900, REF + 7 * DAY_S, REF);
    TEST_ASSERT_TRUE(fabsf(week.driftSPerDay) < 0.2f);
}

static void test_drift_far_off() {
    // 12 часов, отстаёт на 3 с: переписать сразу, -6 с/сутки, оценка грубая.
    const clock_drift::Step s = clock_drift::step(-3000, REF + DAY_S / 2, REF);
    TEST_ASSERT_TRUE(s.write);
    TEST_ASSERT_TRUE(s.rough);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -6.0f, s.driftSPerDay);
    // За час — переписать, но уход не считать.
    const clock_drift::Step h = clock_drift::step(-3000, REF + 3600, REF);
    TEST_ASSERT_TRUE(h.write);
    TEST_ASSERT_TRUE(isnan(h.driftSPerDay));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_should_ring);
    RUN_TEST(test_ramp);
    RUN_TEST(test_drift_first_sync_writes);
    RUN_TEST(test_drift_waits_a_week);
    RUN_TEST(test_drift_after_week);
    RUN_TEST(test_drift_good_module_no_false_alarm);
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
