// =============================================================================
//  Тесты разбора Telegram Bot API (lib/aegis_logic/telegram_data)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_telegram_data
//  Запуск на плате:       pio test -e aegisdesk -f test_telegram_data
// =============================================================================

#include <string.h>

#include <string>
#include <unity.h>

#include "telegram_data.h"

using namespace telegram_data;

void setUp() {}
void tearDown() {}

static void test_parse_two_messages() {
    static const char json[] =
        R"({"ok":true,"result":[)"
        R"({"update_id":100,"message":{"message_id":1,"from":{"id":42,"first_name":"Den"},)"
        R"("chat":{"id":42,"type":"private"},"date":1,"text":"/status"}},)"
        R"({"update_id":101,"message":{"message_id":2,"from":{"id":7,"first_name":"Чужой"},)"
        R"("chat":{"id":-1001234567890,"type":"group"},"date":2,"text":"привет"}}]})";
    Message m[MAX_MESSAGES];
    int64_t last = 0;
    TEST_ASSERT_EQUAL(2, parseUpdates(json, strlen(json), m, last));
    TEST_ASSERT_TRUE(last == 101);
    TEST_ASSERT_TRUE(m[0].chatId == 42);
    TEST_ASSERT_EQUAL_STRING("/status", m[0].text);
    TEST_ASSERT_EQUAL_STRING("Den", m[0].fromName);
    TEST_ASSERT_TRUE(m[1].chatId == -1001234567890LL);  // больше 2^31
    TEST_ASSERT_EQUAL_STRING("привет", m[1].text);
}

static void test_non_text_counted_in_offset() {
    // Стикер: текста нет, но update_id учитываем, чтобы не получать его снова.
    static const char json[] =
        R"({"ok":true,"result":[{"update_id":555,"message":{"chat":{"id":1},"sticker":{}}}]})";
    Message m[MAX_MESSAGES];
    int64_t last = 0;
    TEST_ASSERT_EQUAL(0, parseUpdates(json, strlen(json), m, last));
    TEST_ASSERT_TRUE(last == 555);
}

static void test_overflow_not_acknowledged() {
    // 10 команд в одном ответе: разбираем 8, а update_id сдвигаем только до
    // восьмой. Девятая и десятая придут в следующем опросе, а не потеряются.
    std::string json = R"({"ok":true,"result":[)";
    for (int i = 0; i < 10; ++i) {
        if (i) json += ",";
        json += R"({"update_id":)" + std::to_string(200 + i) +
                R"(,"message":{"chat":{"id":42},"text":"/status"}})";
    }
    json += "]}";
    Message m[MAX_MESSAGES];
    int64_t last = 0;
    TEST_ASSERT_EQUAL(MAX_MESSAGES, parseUpdates(json.c_str(), json.size(), m, last));
    TEST_ASSERT_TRUE(last == 200 + MAX_MESSAGES - 1);
}

static void test_empty_and_error() {
    Message m[MAX_MESSAGES];
    int64_t last = 9;
    static const char empty[] = R"({"ok":true,"result":[]})";
    TEST_ASSERT_EQUAL(0, parseUpdates(empty, strlen(empty), m, last));
    TEST_ASSERT_TRUE(last == 9);
    static const char err[] = R"({"ok":false,"error_code":401,"description":"Unauthorized"})";
    TEST_ASSERT_EQUAL(-1, parseUpdates(err, strlen(err), m, last));
}

static void test_build_send_message_escapes() {
    char buf[256];
    const size_t n = buildSendMessage(42, "CO\xE2\x82\x82 1350 \"плохо\"\nпроветри", buf, sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_NOT_NULL(strstr(buf, "\"chat_id\":42"));
    TEST_ASSERT_NOT_NULL(strstr(buf, "\\\"плохо\\\"\\nпроветри"));
    char tiny[10];
    TEST_ASSERT_EQUAL(0, buildSendMessage(42, "длинный текст", tiny, sizeof(tiny)));
}

static void test_command_of() {
    char cmd[16];
    commandOf("/status", cmd, sizeof(cmd));
    TEST_ASSERT_EQUAL_STRING("status", cmd);
    commandOf("/Air@AegisDeskBot extra", cmd, sizeof(cmd));
    TEST_ASSERT_EQUAL_STRING("air", cmd);
    commandOf("привет", cmd, sizeof(cmd));
    TEST_ASSERT_EQUAL_STRING("", cmd);
}

static void test_photo_head_and_tail() {
    char head[512];
    const size_t n = buildPhotoHead(42, "Снимок", head, sizeof(head));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_EQUAL(n, strlen(head));
    TEST_ASSERT_NOT_NULL(strstr(head, "name=\"chat_id\"\r\n\r\n42\r\n"));
    TEST_ASSERT_NOT_NULL(strstr(head, "Снимок"));
    // Заголовок кончается пустой строкой: дальше сразу байты JPEG.
    TEST_ASSERT_EQUAL_STRING("Content-Type: image/jpeg\r\n\r\n",
                             head + n - strlen("Content-Type: image/jpeg\r\n\r\n"));
    TEST_ASSERT_NOT_NULL(strstr(photoTail(), "--" TELEGRAM_PHOTO_BOUNDARY "--"));
    char tiny[16];
    TEST_ASSERT_EQUAL(0, buildPhotoHead(42, "", tiny, sizeof(tiny)));
}

static void test_local_addresses() {
    TEST_ASSERT_TRUE(isLocalIPv4(192, 168));
    TEST_ASSERT_TRUE(isLocalIPv4(10, 0));
    TEST_ASSERT_TRUE(isLocalIPv4(172, 16));
    TEST_ASSERT_TRUE(isLocalIPv4(172, 31));
    TEST_ASSERT_TRUE(isLocalIPv4(100, 101));  // Tailscale
    TEST_ASSERT_FALSE(isLocalIPv4(172, 32));
    TEST_ASSERT_FALSE(isLocalIPv4(100, 63));
    TEST_ASSERT_FALSE(isLocalIPv4(8, 8));
    TEST_ASSERT_FALSE(isLocalIPv4(192, 169));
}

static void test_parse_duration() {
    TEST_ASSERT_EQUAL_INT32(8 * 3600, parseDuration("8h"));
    TEST_ASSERT_EQUAL_INT32(8 * 3600, parseDuration("8"));
    TEST_ASSERT_EQUAL_INT32(30 * 60, parseDuration("30m"));
    TEST_ASSERT_EQUAL_INT32(2 * 86400, parseDuration("2d"));
    TEST_ASSERT_EQUAL_INT32(7 * 86400, parseDuration("30d"));  // не больше недели
    TEST_ASSERT_EQUAL_INT32(0, parseDuration("off"));
    TEST_ASSERT_EQUAL_INT32(-1, parseDuration("abc"));
    TEST_ASSERT_EQUAL_INT32(-1, parseDuration("8x"));
    TEST_ASSERT_EQUAL_INT32(-1, parseDuration(""));
}

static void test_utf8_tail() {
    char a[] = "тест";  // 8 байт
    TEST_ASSERT_EQUAL(8, telegram_data::utf8SafeLength(a));
    a[7] = '\0';  // половина «т»
    telegram_data::trimUtf8(a);
    TEST_ASSERT_EQUAL_STRING("тес", a);
    char b[] = "ok \xF0\x9F\x94";  // смайлик без последнего байта
    telegram_data::trimUtf8(b);
    TEST_ASSERT_EQUAL_STRING("ok ", b);
    TEST_ASSERT_EQUAL(4, telegram_data::utf8SafeLength("\xF0\x9F\x94\x94"));
    TEST_ASSERT_EQUAL(0, telegram_data::utf8SafeLength(""));
    char out[200];
    telegram_data::buildSendMessage(1, "да\xD0", out, sizeof(out));
    TEST_ASSERT_NOT_NULL(strstr(out, "\"да\""));
}

static void test_send_verdict() {
    using V = telegram_data::SendVerdict;
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(200) == V::Ok);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(-1) == V::Retry);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(429) == V::Retry);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(502) == V::Retry);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(400) == V::Drop);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(403) == V::Drop);
    TEST_ASSERT_TRUE(telegram_data::sendVerdict(401) == V::BadToken);
    const char* j = "{\"ok\":false,\"error_code\":429,\"parameters\":{\"retry_after\":35}}";
    TEST_ASSERT_EQUAL_UINT32(35, telegram_data::parseRetryAfter(j, strlen(j)));
    TEST_ASSERT_EQUAL_UINT32(0, telegram_data::parseRetryAfter("x", 1));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_parse_two_messages);
    RUN_TEST(test_non_text_counted_in_offset);
    RUN_TEST(test_overflow_not_acknowledged);
    RUN_TEST(test_empty_and_error);
    RUN_TEST(test_build_send_message_escapes);
    RUN_TEST(test_command_of);
    RUN_TEST(test_photo_head_and_tail);
    RUN_TEST(test_local_addresses);
    RUN_TEST(test_parse_duration);
    RUN_TEST(test_utf8_tail);
    RUN_TEST(test_send_verdict);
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
