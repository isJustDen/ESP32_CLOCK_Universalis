// =============================================================================
//  Тесты логики слова-активатора (lib/aegis_logic/wake_detect)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_wake_detect
//  Запуск на плате:       pio test -e aegisdesk -f test_wake_detect
// =============================================================================

#include <string.h>
#include <unity.h>

#include "wake_detect.h"

using namespace wake_detect;

void setUp() {}
void tearDown() {}

static void test_quantize() {
    TEST_ASSERT_EQUAL_INT8(-128, quantizeFeature(0));
    TEST_ASSERT_EQUAL_INT8(0, quantizeFeature(333));
    TEST_ASSERT_EQUAL_INT8(127, quantizeFeature(666));
    TEST_ASSERT_EQUAL_INT8(127, quantizeFeature(5000));
}

// Прогнать n кусков 10 мс; ответ нейросети — каждый третий кусок (как у моделей microWakeWord).
static int feed(Detector& d, int slices, uint8_t prob) {
    int hits = 0;
    for (int i = 0; i < slices; ++i) {
        if (d.update(i % 3 == 2, prob)) ++hits;
    }
    return hits;
}

static void test_no_detect_in_first_second() {
    Detector d(200, 5);
    // Слово «звучит» сразу после старта — первые 100 кусков молчим.
    TEST_ASSERT_EQUAL(0, feed(d, 90, 255));
}

static void test_detect_once_per_word() {
    Detector d(200, 5);
    TEST_ASSERT_EQUAL(0, feed(d, 150, 10));   // тишина, пауза отсчиталась
    TEST_ASSERT_EQUAL(1, feed(d, 60, 250));   // слово: ровно одно срабатывание
    TEST_ASSERT_EQUAL(0, feed(d, 60, 250));   // слово тянется — повторов нет
}

static void test_below_cutoff() {
    Detector d(200, 5);
    TEST_ASSERT_EQUAL(0, feed(d, 150, 10));
    TEST_ASSERT_EQUAL(0, feed(d, 60, 190));   // похоже, но ниже порога
}

static void test_single_spike_ignored() {
    Detector d(200, 5);
    TEST_ASSERT_EQUAL(0, feed(d, 150, 10));
    // Один громкий ответ среди тихих: среднее за 5 ответов ниже порога.
    int hits = 0;
    for (int i = 0; i < 30; ++i) {
        const bool fresh = i % 3 == 2;
        hits += d.update(fresh, (fresh && i == 14) ? 255 : 10);
    }
    TEST_ASSERT_EQUAL(0, hits);
}

static void test_crc32() {
    const uint8_t text[] = "123456789";
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(0, text, 9));  // эталон CRC-32
    // По кускам — то же самое.
    TEST_ASSERT_EQUAL_HEX32(0xCBF43926u, crc32(crc32(0, text, 4), text + 4, 5));
}

static void test_header() {
    ModelHeader h = {};
    h.magic = MODEL_MAGIC;
    h.size = 60000;
    strcpy(h.name, "arkadiy");
    TEST_ASSERT_TRUE(headerValid(h, 100000));
    TEST_ASSERT_FALSE(headerValid(h, 50000));  // не влезает
    h.magic = 0xFFFFFFFFu;                     // чистый флеш
    TEST_ASSERT_FALSE(headerValid(h, 100000));
}

static void test_model_name() {
    char n[52];
    modelNameFromFile("C:\\Downloads\\Arkadiy.tflite", n, sizeof(n));
    TEST_ASSERT_EQUAL_STRING("arkadiy", n);
    modelNameFromFile("hey_jarvis_v2.tflite", n, sizeof(n));
    TEST_ASSERT_EQUAL_STRING("hey_jarvis_v2", n);
    modelNameFromFile("аркадий.tflite", n, sizeof(n));
    TEST_ASSERT_EQUAL_STRING("custom", n);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_quantize);
    RUN_TEST(test_no_detect_in_first_second);
    RUN_TEST(test_detect_once_per_word);
    RUN_TEST(test_below_cutoff);
    RUN_TEST(test_single_spike_ignored);
    RUN_TEST(test_crc32);
    RUN_TEST(test_header);
    RUN_TEST(test_model_name);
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
