// =============================================================================
//  Тесты энкодера, кнопки и тумблера (lib/aegis_logic/encoder)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_encoder
//  Запуск на плате:       pio test -e aegisdesk -f test_encoder
//  Состояние контактов: true = замкнут.
// =============================================================================

#include <unity.h>

#include "encoder.h"

using namespace encoder;

void setUp() {}
void tearDown() {}

// Один щелчок по часовой: 00 -> 01 -> 11 -> 10 -> 00 (A, B).
static int clickCw(Decoder& d) {
    int sum = 0;
    sum += d.update(false, true);
    sum += d.update(true, true);
    sum += d.update(true, false);
    sum += d.update(false, false);
    return sum;
}

// Один щелчок против часовой: 00 -> 10 -> 11 -> 01 -> 00.
static int clickCcw(Decoder& d) {
    int sum = 0;
    sum += d.update(true, false);
    sum += d.update(true, true);
    sum += d.update(false, true);
    sum += d.update(false, false);
    return sum;
}

static void test_one_click_each_way() {
    Decoder d;
    d.update(false, false);  // первое чтение — только запоминаем
    TEST_ASSERT_EQUAL(1, clickCw(d));
    TEST_ASSERT_EQUAL(-1, clickCcw(d));
}

static void test_step_reported_at_rest() {
    // Пока ручка между щелчками, шаг не засчитан.
    Decoder d;
    d.update(false, false);
    TEST_ASSERT_EQUAL(0, d.update(false, true));
    TEST_ASSERT_EQUAL(0, d.update(true, true));
    TEST_ASSERT_EQUAL(0, d.update(true, false));
    TEST_ASSERT_EQUAL(1, d.update(false, false));
}

static void test_bounce_does_not_count() {
    // Дребезг на одной фазе туда-обратно: щелчка нет.
    Decoder d;
    d.update(false, false);
    int sum = 0;
    for (int i = 0; i < 5; ++i) {
        sum += d.update(false, true);
        sum += d.update(false, false);
    }
    TEST_ASSERT_EQUAL(0, sum);
}

static void test_missed_transition_still_counts() {
    // Пропущено чтение состояния 11: 00 -> 01 -> 10 (скачок) -> 00.
    Decoder d;
    d.update(false, false);
    int sum = 0;
    sum += d.update(false, true);
    sum += d.update(true, false);
    sum += d.update(false, false);
    TEST_ASSERT_EQUAL(1, sum);
}

static void test_reverse() {
    Decoder d(true);
    d.update(false, false);
    TEST_ASSERT_EQUAL(-1, clickCw(d));
}

static void test_button_click() {
    Button b;  // дребезг 20 мс, долгое нажатие 800 мс
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(0, true));
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(25, true));
    TEST_ASSERT_TRUE(b.pressed());
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(200, false));
    TEST_ASSERT_EQUAL(Button::Event::Click, b.update(225, false));
    TEST_ASSERT_FALSE(b.pressed());
}

static void test_button_bounce_ignored() {
    Button b;
    // Импульсы короче 20 мс не считаются нажатием.
    for (uint32_t t = 0; t < 100; t += 10) {
        TEST_ASSERT_EQUAL(Button::Event::None, b.update(t, (t / 10) % 2 == 0));
    }
    TEST_ASSERT_FALSE(b.pressed());
}

static void test_button_long_press() {
    Button b;
    b.update(0, true);
    b.update(25, true);
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(500, true));
    TEST_ASSERT_EQUAL(Button::Event::LongPress, b.update(830, true));
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(900, true));  // один раз
    b.update(1000, false);
    // После долгого нажатия отпускание не даёт Click.
    TEST_ASSERT_EQUAL(Button::Event::None, b.update(1030, false));
}

static void test_switch() {
    Switch s;
    TEST_ASSERT_TRUE(s.update(0, true));   // начальное положение
    TEST_ASSERT_TRUE(s.on());
    TEST_ASSERT_FALSE(s.update(10, false));  // дребезг
    TEST_ASSERT_FALSE(s.update(20, true));
    TEST_ASSERT_FALSE(s.update(100, false));
    TEST_ASSERT_TRUE(s.update(140, false));  // держится 40 мс > 30 мс
    TEST_ASSERT_FALSE(s.on());
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_one_click_each_way);
    RUN_TEST(test_step_reported_at_rest);
    RUN_TEST(test_bounce_does_not_count);
    RUN_TEST(test_missed_transition_still_counts);
    RUN_TEST(test_reverse);
    RUN_TEST(test_button_click);
    RUN_TEST(test_button_bounce_ignored);
    RUN_TEST(test_button_long_press);
    RUN_TEST(test_switch);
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
