// =============================================================================
//  Тесты разбора HTTP-запроса камеры (lib/aegis_logic/http_head)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_http_head
// =============================================================================

#include <string.h>
#include <unity.h>

#include "http_head.h"

void setUp() {}
void tearDown() {}

using http_head::Parser;
using St = http_head::Parser::State;

static St feedAll(Parser& p, const char* s) {
    while (*s) p.feed(*s++);
    return p.state();
}

static void test_normal_request() {
    Parser p;
    TEST_ASSERT_EQUAL(St::Done, feedAll(p, "GET /stream?x=1 HTTP/1.1\r\nHost: a\r\nAUTHORIZATION:  Basic YWJj\r\n\r\n"));
    TEST_ASSERT_EQUAL_STRING("/stream", p.path());
    TEST_ASSERT_EQUAL_STRING("Basic YWJj", p.auth());
}

static void test_waits_for_end() {
    Parser p;
    TEST_ASSERT_EQUAL(St::Reading, feedAll(p, "GET / HTTP/1.1\r\nHost: a\r\n"));
    TEST_ASSERT_EQUAL_STRING("", p.auth());
}

static void test_garbage() {
    Parser post, binary, noSpace;
    TEST_ASSERT_EQUAL(St::Bad, feedAll(post, "POST / HTTP/1.1\r\n"));
    TEST_ASSERT_EQUAL(St::Bad, feedAll(binary, "\x16\x03\x01\n"));
    TEST_ASSERT_EQUAL(St::Bad, feedAll(noSpace, "GET /\n"));
}

static void test_long_foreign_header_is_skipped() {
    // User-Agent на 1000 символов — не повод отказывать.
    Parser p;
    feedAll(p, "GET /photo.jpg HTTP/1.1\r\nUser-Agent: ");
    for (int i = 0; i < 1000; ++i) p.feed('x');
    TEST_ASSERT_EQUAL(St::Done, feedAll(p, "\r\nAuthorization: Basic Zg==\r\n\r\n"));
    TEST_ASSERT_EQUAL_STRING("Basic Zg==", p.auth());
}

static void test_too_large() {
    Parser endless;  // строка без конца
    for (int i = 0; i < 20000; ++i) endless.feed('x');
    TEST_ASSERT_EQUAL(St::TooLarge, endless.state());
    Parser longAuth;
    feedAll(longAuth, "GET / HTTP/1.1\r\nAuthorization: Basic ");
    for (int i = 0; i < 300; ++i) longAuth.feed('A');
    TEST_ASSERT_EQUAL(St::TooLarge, feedAll(longAuth, "\r\n"));
    Parser longPath;
    feedAll(longPath, "GET /");
    for (int i = 0; i < 100; ++i) longPath.feed('a');
    TEST_ASSERT_EQUAL(St::TooLarge, feedAll(longPath, " HTTP/1.1\r\n"));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_normal_request);
    RUN_TEST(test_waits_for_end);
    RUN_TEST(test_garbage);
    RUN_TEST(test_long_foreign_header_is_skipped);
    RUN_TEST(test_too_large);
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
