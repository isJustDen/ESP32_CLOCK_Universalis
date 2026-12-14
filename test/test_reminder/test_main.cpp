// =============================================================================
//  Тесты разбора напоминаний (lib/aegis_logic/reminder)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_reminder
//  Запуск на плате:       pio test -e aegisdesk -f test_reminder
// =============================================================================

#include <string.h>
#include <unity.h>

#include "reminder.h"

using namespace reminder;

void setUp() {}
void tearDown() {}

// «Сейчас» — 10:00:30 местного времени.
static const int64_t NOW = 1800000000;
static const int32_t SOD = 10 * 3600 + 30;

static void test_clock_today() {
    const char* text = nullptr;
    const int64_t w = parse("18:30 выключить духовку", NOW, SOD, &text);
    TEST_ASSERT_EQUAL_INT64(NOW + (18 * 3600 + 30 * 60 - SOD), w);
    TEST_ASSERT_EQUAL_STRING("выключить духовку", text);
}

static void test_clock_tomorrow() {
    const int64_t w = parse("7:00 встать", NOW, SOD, nullptr);
    TEST_ASSERT_EQUAL_INT64(NOW + (7 * 3600 - SOD) + 86400, w);
}

static void test_relative() {
    const char* text = nullptr;
    TEST_ASSERT_EQUAL_INT64(NOW + 30 * 60, parse("30m чай", NOW, SOD, &text));
    TEST_ASSERT_EQUAL_STRING("чай", text);
    TEST_ASSERT_EQUAL_INT64(NOW + 2 * 3600, parse("  2h", NOW, SOD, &text));
    TEST_ASSERT_EQUAL_STRING("", text);
}

static void test_bad() {
    TEST_ASSERT_EQUAL_INT64(0, parse("", NOW, SOD, nullptr));
    TEST_ASSERT_EQUAL_INT64(0, parse("завтра чай", NOW, SOD, nullptr));
    TEST_ASSERT_EQUAL_INT64(0, parse("25:00 x", NOW, SOD, nullptr));
    TEST_ASSERT_EQUAL_INT64(0, parse("off", NOW, SOD, nullptr));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_clock_today);
    RUN_TEST(test_clock_tomorrow);
    RUN_TEST(test_relative);
    RUN_TEST(test_bad);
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
