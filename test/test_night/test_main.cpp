// =============================================================================
//  Тесты ночного интервала (lib/aegis_logic/night)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_night
//  Запуск на плате:       pio test -e aegisdesk -f test_night
// =============================================================================

#include <unity.h>

#include "night.h"

using namespace night;

void setUp() {}
void tearDown() {}

static void test_parse() {
    Window w = parse("23-7");
    TEST_ASSERT_TRUE(w.enabled);
    TEST_ASSERT_EQUAL(23 * 60, w.startMin);
    TEST_ASSERT_EQUAL(7 * 60, w.endMin);
    w = parse("22:30 - 06:45");
    TEST_ASSERT_TRUE(w.enabled);
    TEST_ASSERT_EQUAL(22 * 60 + 30, w.startMin);
    TEST_ASSERT_EQUAL(6 * 60 + 45, w.endMin);
}

static void test_parse_bad() {
    TEST_ASSERT_FALSE(parse("").enabled);
    TEST_ASSERT_FALSE(parse(nullptr).enabled);
    TEST_ASSERT_FALSE(parse("25-7").enabled);
    TEST_ASSERT_FALSE(parse("23").enabled);
    TEST_ASSERT_FALSE(parse("23-7x").enabled);
    TEST_ASSERT_FALSE(parse("7-7").enabled);
    TEST_ASSERT_FALSE(parse("23:5-7").enabled);
}

static void test_over_midnight() {
    const Window w = parse("23-7");
    TEST_ASSERT_FALSE(isNight(w, 22 * 60 + 59));
    TEST_ASSERT_TRUE(isNight(w, 23 * 60));      // начало входит
    TEST_ASSERT_TRUE(isNight(w, 0));
    TEST_ASSERT_TRUE(isNight(w, 6 * 60 + 59));
    TEST_ASSERT_FALSE(isNight(w, 7 * 60));      // конец не входит
    TEST_ASSERT_FALSE(isNight(w, 12 * 60));
}

static void test_same_day() {
    const Window w = parse("1-6");
    TEST_ASSERT_FALSE(isNight(w, 0));
    TEST_ASSERT_TRUE(isNight(w, 3 * 60));
    TEST_ASSERT_FALSE(isNight(w, 6 * 60));
    TEST_ASSERT_FALSE(isNight(Window{}, 3 * 60));  // выключено
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse);
    RUN_TEST(test_parse_bad);
    RUN_TEST(test_over_midnight);
    RUN_TEST(test_same_day);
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
