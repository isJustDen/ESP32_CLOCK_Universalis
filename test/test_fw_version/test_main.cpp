// =============================================================================
//  Тесты сравнения версий прошивки (lib/aegis_logic/fw_version)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_fw_version
// =============================================================================

#include <unity.h>

#include "fw_version.h"

using namespace fw_version;

void setUp() {}
void tearDown() {}

static void test_parse_forms() {
    Version v;
    TEST_ASSERT_TRUE(parse("v2.1", v));
    TEST_ASSERT_EQUAL(2, v.major);
    TEST_ASSERT_EQUAL(1, v.minor);
    TEST_ASSERT_EQUAL(0, v.patch);
    TEST_ASSERT_TRUE(parse("v2.1.4", v));
    TEST_ASSERT_EQUAL(4, v.patch);
    TEST_ASSERT_TRUE(parse("v2.1-3-gabc1234", v));
    TEST_ASSERT_EQUAL(3, v.ahead);
    TEST_ASSERT_TRUE(parse("v2.1-3-gabc1234-dirty", v));
    TEST_ASSERT_TRUE(parse("v2.1-dirty", v));
    TEST_ASSERT_TRUE(parse("2.10", v));
    TEST_ASSERT_EQUAL(10, v.minor);
}

static void test_parse_rejects() {
    Version v;
    TEST_ASSERT_FALSE(parse("dev", v));
    TEST_ASSERT_FALSE(parse("abc1234", v));  // голый хеш без меток
    TEST_ASSERT_FALSE(parse("v2", v));
    TEST_ASSERT_FALSE(parse("v2.1 junk", v));
    TEST_ASSERT_FALSE(parse("", v));
    TEST_ASSERT_FALSE(parse(nullptr, v));
}

static void test_offer() {
    TEST_ASSERT_TRUE(offer("v2.1", "v2.2") == Offer::Newer);
    TEST_ASSERT_TRUE(offer("v2.1", "v2.1") == Offer::Same);
    TEST_ASSERT_TRUE(offer("v2.9", "v2.10") == Offer::Newer);  // числа, не строки
    // Своя сборка после метки новее релиза: откат не предлагаем.
    TEST_ASSERT_TRUE(offer("v2.1-3-gabc1234-dirty", "v2.1") == Offer::Older);
    TEST_ASSERT_TRUE(offer("v2.2", "v2.1") == Offer::Older);
    TEST_ASSERT_TRUE(offer("dev", "v2.1") == Offer::Unknown);
    TEST_ASSERT_TRUE(offer("v2.1", "<html>") == Offer::BadRemote);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_forms);
    RUN_TEST(test_parse_rejects);
    RUN_TEST(test_offer);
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
