// =============================================================================
//  Тесты цвета ленты (lib/aegis_logic/led_logic)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_led_logic
//  Запуск на плате:       pio test -e aegisdesk -f test_led_logic
// =============================================================================

#include <unity.h>

#include "led_logic.h"

using namespace led_logic;
using air_quality::Level;

void setUp() {}
void tearDown() {}

static void test_levels() {
    TEST_ASSERT_EQUAL_UINT8(255, baseColor(Level::Good, false, 0).g);
    TEST_ASSERT_EQUAL_UINT8(0, baseColor(Level::Good, false, 0).r);
    TEST_ASSERT_EQUAL_UINT8(255, baseColor(Level::Bad, false, 0).r);
    TEST_ASSERT_EQUAL_UINT8(160, baseColor(Level::Moderate, false, 0).g);
    const Rgb off = baseColor(Level::Unknown, false, 0);
    TEST_ASSERT_EQUAL_UINT8(0, off.r + off.g + off.b);
}

static void test_alarm_blinks_over_air() {
    TEST_ASSERT_EQUAL_UINT8(255, baseColor(Level::Good, true, 100).r);  // тревога важнее воздуха
    TEST_ASSERT_EQUAL_UINT8(0, baseColor(Level::Good, true, 100).g);
    TEST_ASSERT_EQUAL_UINT8(0, baseColor(Level::Good, true, 700).r);    // вторая половина секунды
}

static void test_scale() {
    TEST_ASSERT_EQUAL_UINT8(255, scale(Rgb{255, 0, 0}, 255).r);
    TEST_ASSERT_EQUAL_UINT8(128, scale(Rgb{255, 0, 0}, 128).r);
    TEST_ASSERT_EQUAL_UINT8(1, scale(Rgb{255, 0, 0}, 1).r);
    TEST_ASSERT_EQUAL_UINT8(0, scale(Rgb{255, 0, 0}, 0).r);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_levels);
    RUN_TEST(test_alarm_blinks_over_air);
    RUN_TEST(test_scale);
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
