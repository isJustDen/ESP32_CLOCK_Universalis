// =============================================================================
//  Тесты подсказки «можно закрывать окно» (lib/aegis_logic/airing)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_airing
//  Запуск на плате:       pio test -e aegisdesk -f test_airing
// =============================================================================

#include <unity.h>

#include "airing.h"

using namespace airing;

void setUp() {}
void tearDown() {}

static const uint32_t MIN = 60000UL;

// Шесть минут спокойного воздуха: проветривания нет.
static Event feed(Watch& w, uint32_t& t, float co2, float temp, int minutes) {
    Event last = Event::None;
    for (int i = 0; i < minutes; ++i) {
        const Event e = w.update(t, co2, temp);
        if (e != Event::None) last = e;
        t += MIN;
    }
    return last;
}

static void test_close_when_fresh() {
    Watch w;
    uint32_t t = 0;
    TEST_ASSERT_EQUAL(Event::None, feed(w, t, 1300, 23, 6));
    TEST_ASSERT_FALSE(w.active());
    TEST_ASSERT_EQUAL(Event::Started, feed(w, t, 1100, 22.5f, 1));  // минус 200 ppm за 5 минут
    TEST_ASSERT_TRUE(w.active());
    TEST_ASSERT_EQUAL(Event::None, feed(w, t, 800, 22, 3));
    TEST_ASSERT_EQUAL(Event::CanClose, feed(w, t, 550, 21.5f, 1));
    TEST_ASSERT_FALSE(w.active());
}

static void test_close_when_cold() {
    Watch w;
    uint32_t t = 0;
    feed(w, t, 900, 22, 6);
    TEST_ASSERT_EQUAL(Event::Started, feed(w, t, 880, 20.4f, 1));  // минус 1,6 °C
    TEST_ASSERT_EQUAL(Event::CanClose, feed(w, t, 850, 19.9f, 1));  // минус 2,1 °C от начала
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 2.1f, w.tempDrop());
}

static void test_quiet_after_hint() {
    Watch w;
    uint32_t t = 0;
    feed(w, t, 1300, 23, 6);
    feed(w, t, 1100, 23, 1);
    TEST_ASSERT_EQUAL(Event::CanClose, feed(w, t, 500, 23, 1));
    // Новое падение в первые 30 минут — молчим.
    TEST_ASSERT_EQUAL(Event::None, feed(w, t, 300, 23, 20));
}

static void test_noise_ignored() {
    Watch w;
    uint32_t t = 0;
    feed(w, t, 1000, 22, 6);
    TEST_ASSERT_EQUAL(Event::None, feed(w, t, 920, 21.8f, 1));
    TEST_ASSERT_EQUAL(Event::None, feed(w, t, NAN, NAN, 1));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_close_when_fresh);
    RUN_TEST(test_close_when_cold);
    RUN_TEST(test_quiet_after_hint);
    RUN_TEST(test_noise_ignored);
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
