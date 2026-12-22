// =============================================================================
//  Тесты сертификата из поля настроек (lib/aegis_logic/pem)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_pem
// =============================================================================

#include <string.h>
#include <unity.h>

#include "pem.h"

void setUp() {}
void tearDown() {}

// 300 символов base64 (содержимое не важно, важна форма).
static void fill(char* b, int n) {
    for (int i = 0; i < n; ++i) b[i] = "ABCDabcd0123+/"[i % 14];
    b[n] = '\0';
}

static void test_one_line_and_full_give_same() {
    char body[301], in[500], a[600], b[600];
    fill(body, 300);
    snprintf(in, sizeof(in), "-----BEGIN CERTIFICATE-----%s-----END CERTIFICATE-----", body);
    const size_t n = pem::normalizeCert(in, a, sizeof(a));  // поле веб-страницы съело переводы строк
    TEST_ASSERT_EQUAL(strlen(a), n);
    TEST_ASSERT_EQUAL(0, strncmp(a, "-----BEGIN CERTIFICATE-----\nABCD", 32));
    TEST_ASSERT_EQUAL('\n', a[28 + 64]);  // строки по 64 символа
    TEST_ASSERT_NOT_NULL(strstr(a, "\n-----END CERTIFICATE-----\n"));
    TEST_ASSERT_EQUAL(n, pem::normalizeCert(a, b, sizeof(b)));  // правильный PEM не меняется
    TEST_ASSERT_EQUAL_STRING(a, b);
    TEST_ASSERT_EQUAL(n, pem::normalizeCert(body, b, sizeof(b)));  // только base64
    TEST_ASSERT_EQUAL_STRING(a, b);
}

static void test_rejects() {
    char body[301], out[600], small[100];
    fill(body, 300);
    TEST_ASSERT_EQUAL(0, pem::normalizeCert("", out, sizeof(out)));
    TEST_ASSERT_EQUAL(0, pem::normalizeCert("привет", out, sizeof(out)));
    TEST_ASSERT_EQUAL(0, pem::normalizeCert("ABCD", out, sizeof(out)));
    TEST_ASSERT_EQUAL(0, pem::normalizeCert(body, small, sizeof(small)));  // не влез
    TEST_ASSERT_EQUAL_STRING("", small);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_one_line_and_full_give_same);
    RUN_TEST(test_rejects);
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
