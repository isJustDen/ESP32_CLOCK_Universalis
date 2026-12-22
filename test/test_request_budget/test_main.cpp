// =============================================================================
//  Тесты пауз после ошибок и счётчика запросов (lib/aegis_logic/request_budget)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_request_budget
// =============================================================================

#include <string.h>
#include <unity.h>

#include "request_budget.h"

void setUp() {}
void tearDown() {}

using namespace request_budget;
static constexpr uint32_t MIN = 60000;

static void test_backoff_grows_to_hour() {
    TEST_ASSERT_EQUAL_UINT32(2 * MIN, backoffMs(1));
    TEST_ASSERT_EQUAL_UINT32(4 * MIN, backoffMs(2));
    TEST_ASSERT_EQUAL_UINT32(32 * MIN, backoffMs(5));
    TEST_ASSERT_EQUAL_UINT32(60 * MIN, backoffMs(6));
    TEST_ASSERT_EQUAL_UINT32(60 * MIN, backoffMs(1000));
}

static void test_next_delay() {
    TEST_ASSERT_EQUAL_UINT32(15 * MIN, nextDelayMs(15 * MIN, 0, 200));
    TEST_ASSERT_EQUAL_UINT32(2 * MIN, nextDelayMs(15 * MIN, 1, -1));   // нет связи — скоро ещё раз
    TEST_ASSERT_EQUAL_UINT32(15 * MIN, nextDelayMs(15 * MIN, 1, 429)); // лимит — полный период
    TEST_ASSERT_EQUAL_UINT32(60 * MIN, nextDelayMs(15 * MIN, 9, 401)); // и дальше растёт
    TEST_ASSERT_EQUAL_UINT32(360 * MIN, nextDelayMs(360 * MIN, 9, 402));
}

static void test_counter() {
    Counter c;
    c.add(0);  // время ещё не известно
    c.add(20261222);
    TEST_ASSERT_EQUAL_UINT32(2, c.day);
    c.add(20261223);
    TEST_ASSERT_EQUAL_UINT32(1, c.day);
    TEST_ASSERT_EQUAL_UINT32(3, c.month);
    c.add(0);  // после перезагрузки, до времени из интернета: счёт не теряется
    TEST_ASSERT_EQUAL_UINT32(4, c.month);
    c.add(20270101);
    TEST_ASSERT_EQUAL_UINT32(1, c.day);
    TEST_ASSERT_EQUAL_UINT32(1, c.month);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_backoff_grows_to_hour);
    RUN_TEST(test_next_delay);
    RUN_TEST(test_counter);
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
