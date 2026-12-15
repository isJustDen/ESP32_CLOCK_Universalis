// =============================================================================
//  Тесты обработки звука (lib/aegis_logic/audio_dsp)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_audio_dsp
//  Запуск на плате:       pio test -e aegisdesk -f test_audio_dsp
// =============================================================================

#include <math.h>
#include <string.h>
#include <unity.h>

#include "audio_dsp.h"

using namespace audio_dsp;

void setUp() {}
void tearDown() {}

// Синус частоты freq при 48 кГц, амплитуда amp (в единицах 16 бит после сдвига 14).
static void makeSine(int32_t* buf, size_t n, float freq, float amp16) {
    for (size_t i = 0; i < n; ++i) {
        buf[i] = (int32_t)(amp16 * (1 << 14) * sinf(2.0f * (float)M_PI * freq * i / 48000.0f));
    }
}

static int32_t s_in[4800];
static int16_t s_out[1600];

// 1 кГц (голос) проходит, громкость почти не меняется.
static void test_decimator_passes_voice() {
    Decimator d(14);
    makeSine(s_in, 4800, 1000.0f, 10000.0f);
    const size_t n = d.process(s_in, 4800, s_out, 1600);
    TEST_ASSERT_EQUAL(1600, n);
    // Синус амплитуды 10000: RMS = 7071 -> -13,3 дБ. Начало (разгон фильтра) пропускаем.
    TEST_ASSERT_FLOAT_WITHIN(1.0f, -13.3f, levelDb(s_out + 100, 1500));
}

// 12 кГц (выше половины от 16 кГц) должно быть сильно подавлено.
static void test_decimator_blocks_high() {
    Decimator d(14);
    makeSine(s_in, 4800, 12000.0f, 10000.0f);
    const size_t n = d.process(s_in, 4800, s_out, 1600);
    TEST_ASSERT_EQUAL(1600, n);
    TEST_ASSERT_TRUE(levelDb(s_out + 100, 1500) < -45.0f);
}

static void test_level_silence() {
    int16_t zeros[100] = {};
    TEST_ASSERT_EQUAL_FLOAT(-90.0f, levelDb(zeros, 100));
    TEST_ASSERT_EQUAL_FLOAT(-90.0f, levelDb(zeros, 0));
}

// Фон -60 дБ, потом речь -30 дБ 1 с, потом пауза 1 с -> Done.
static void test_phrase_normal() {
    PhraseDetector p;
    for (int i = 0; i < 10; ++i) p.update(-60.0f, 32);           // 320 мс фона
    TEST_ASSERT_EQUAL(PhraseDetector::State::Waiting, p.state());
    TEST_ASSERT_FLOAT_WITHIN(0.1f, -48.0f, p.thresholdDb());
    for (int i = 0; i < 30; ++i) p.update(-30.0f, 32);
    TEST_ASSERT_EQUAL(PhraseDetector::State::Speaking, p.state());
    for (int i = 0; i < 20; ++i) p.update(-60.0f, 32);           // 640 мс: ещё не конец
    TEST_ASSERT_EQUAL(PhraseDetector::State::Speaking, p.state());
    for (int i = 0; i < 10; ++i) p.update(-60.0f, 32);
    TEST_ASSERT_EQUAL(PhraseDetector::State::Done, p.state());
}

// Короткий щелчок — не речь; молчание 5 с -> NoSpeech.
static void test_phrase_click_and_silence() {
    PhraseDetector p;
    for (int i = 0; i < 10; ++i) p.update(-60.0f, 32);
    p.update(-20.0f, 32);                                        // щелчок 32 мс
    TEST_ASSERT_EQUAL(PhraseDetector::State::Waiting, p.state());
    for (int i = 0; i < 200; ++i) p.update(-60.0f, 32);
    TEST_ASSERT_EQUAL(PhraseDetector::State::NoSpeech, p.state());
}

// Говорит без пауз -> через 8 с TooLong.
static void test_phrase_too_long() {
    PhraseDetector p;
    for (int i = 0; i < 10; ++i) p.update(-60.0f, 32);
    for (int i = 0; i < 300; ++i) p.update(-30.0f, 32);
    TEST_ASSERT_EQUAL(PhraseDetector::State::TooLong, p.state());
}

static void test_wav_header() {
    uint8_t h[WAV_HEADER_SIZE];
    writeWavHeader(h, 16000, 32000);
    TEST_ASSERT_EQUAL_MEMORY("RIFF", h, 4);
    TEST_ASSERT_EQUAL_MEMORY("WAVE", h + 8, 4);
    TEST_ASSERT_EQUAL_MEMORY("data", h + 36, 4);
    TEST_ASSERT_EQUAL(0x80, h[24]);   // 16000 = 0x3E80
    TEST_ASSERT_EQUAL(0x3E, h[25]);
    TEST_ASSERT_EQUAL(0x00, h[40]);   // 32000 = 0x7D00
    TEST_ASSERT_EQUAL(0x7D, h[41]);
}

static void test_stations_parse() {
    Station st[MAX_STATIONS];
    const int n = parseStations(" Раз | http://a/1 ;плохая;Два|ftp://x;Три|https://b/3", st, MAX_STATIONS);
    TEST_ASSERT_EQUAL(2, n);
    TEST_ASSERT_EQUAL_STRING("Раз", st[0].name);
    TEST_ASSERT_EQUAL_STRING("http://a/1", st[0].url);
    TEST_ASSERT_EQUAL_STRING("Три", st[1].name);
}

static void test_default_stations() {
    Station st[MAX_STATIONS];
    TEST_ASSERT_EQUAL(8, parseStations(DEFAULT_STATIONS, st, MAX_STATIONS));
    TEST_ASSERT_EQUAL(2, parseStations(DEFAULT_STATIONS, st, 2));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_decimator_passes_voice);
    RUN_TEST(test_decimator_blocks_high);
    RUN_TEST(test_level_silence);
    RUN_TEST(test_phrase_normal);
    RUN_TEST(test_phrase_click_and_silence);
    RUN_TEST(test_phrase_too_long);
    RUN_TEST(test_wav_header);
    RUN_TEST(test_stations_parse);
    RUN_TEST(test_default_stations);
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
