// =============================================================================
//  Тесты будильника (lib/aegis_logic/alarm_clock)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_alarm_clock
//  Запуск на плате:       pio test -e aegisdesk -f test_alarm_clock
// =============================================================================

#include <unity.h>

#include "alarm_clock.h"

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

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_should_ring);
    RUN_TEST(test_ramp);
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
