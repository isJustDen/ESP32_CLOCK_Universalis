// =============================================================================
//  Тесты защиты от перебора пароля (lib/aegis_logic/login_guard)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_login_guard
// =============================================================================

#include <unity.h>

#include "login_guard.h"

using login_guard::Guard;

void setUp() {}
void tearDown() {}

static void test_locks_after_limit() {
    Guard g;
    for (int i = 0; i < Guard::LIMIT - 1; ++i) {
        TEST_ASSERT_FALSE(g.fail(1000));
        TEST_ASSERT_FALSE(g.locked(1000));
    }
    TEST_ASSERT_TRUE(g.fail(1000));
    TEST_ASSERT_TRUE(g.locked(1000));
    TEST_ASSERT_EQUAL_UINT32(60, g.secondsLeft(1000));
    TEST_ASSERT_TRUE(g.locked(1000 + Guard::LOCK_MS - 1));
    TEST_ASSERT_FALSE(g.locked(1000 + Guard::LOCK_MS));
}

static void test_success_resets() {
    Guard g;
    for (int i = 0; i < Guard::LIMIT - 1; ++i) g.fail(0);
    g.success();
    TEST_ASSERT_FALSE(g.fail(0));  // счёт начался заново
    TEST_ASSERT_FALSE(g.locked(0));
}

static void test_millis_wraparound() {
    // Блокировка за секунду до переполнения millis() всё равно длится минуту.
    Guard g;
    const uint32_t t = 0xFFFFFFFFu - 1000;
    for (int i = 0; i < Guard::LIMIT; ++i) g.fail(t);
    TEST_ASSERT_TRUE(g.locked(t + 30000));  // после переполнения
    TEST_ASSERT_FALSE(g.locked(t + Guard::LOCK_MS));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_locks_after_limit);
    RUN_TEST(test_success_resets);
    RUN_TEST(test_millis_wraparound);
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
