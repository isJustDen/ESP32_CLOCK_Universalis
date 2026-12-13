// =============================================================================
//  Тесты оценки воздуха (lib/aegis_logic/air_quality)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_air_quality
//  Запуск на плате:       pio test -e aegisdesk -f test_air_quality
//  Каждый TEST_ — одна проверка: «при таких показаниях ждём такой итог».
//  Если тест падает, Unity пишет файл, строку и что ожидалось/что получилось.
// =============================================================================

#include <unity.h>

#include "air_quality.h"

using namespace air_quality;

void setUp() {}
void tearDown() {}

// --- Отдельные показатели: границы из ТЗ --------------------------------------

static void test_co2_boundaries() {
    const Thresholds t;
    TEST_ASSERT_EQUAL(Level::Good,     rateUpper(799.0f, t.co2));
    TEST_ASSERT_EQUAL(Level::Moderate, rateUpper(800.0f, t.co2));   // 800 уже умеренно
    TEST_ASSERT_EQUAL(Level::Moderate, rateUpper(1200.0f, t.co2));  // 1200 ещё умеренно
    TEST_ASSERT_EQUAL(Level::Bad,      rateUpper(1201.0f, t.co2));
}

static void test_temperature_band() {
    const Thresholds t;
    TEST_ASSERT_EQUAL(Level::Good,     rateBand(22.0f, t.temperature));
    TEST_ASSERT_EQUAL(Level::Moderate, rateBand(19.0f, t.temperature));
    TEST_ASSERT_EQUAL(Level::Moderate, rateBand(25.0f, t.temperature));
    TEST_ASSERT_EQUAL(Level::Bad,      rateBand(17.0f, t.temperature));
    TEST_ASSERT_EQUAL(Level::Bad,      rateBand(27.0f, t.temperature));
}

static void test_nan_is_unknown() {
    const Thresholds t;
    TEST_ASSERT_EQUAL(Level::Unknown, rateUpper(NAN, t.co2));
    TEST_ASSERT_EQUAL(Level::Unknown, rateBand(NAN, t.humidity));
}

// --- Итоговая оценка -------------------------------------------------------------

static void test_no_data() {
    Readings r;  // все NAN
    Result res = evaluate(r);
    TEST_ASSERT_EQUAL(Level::Unknown, res.overall);
    TEST_ASSERT_EQUAL(Param::None, res.worst);
}

static void test_all_good() {
    Readings r;
    r.co2Ppm = 600; r.pm25 = 5; r.vocIndex = 100; r.noxIndex = 1;
    r.temperatureC = 22; r.humidityPct = 45;
    Result res = evaluate(r);
    TEST_ASSERT_EQUAL(Level::Good, res.overall);
    TEST_ASSERT_EQUAL(Param::None, res.worst);
    TEST_ASSERT_EQUAL_STRING("Воздух в норме", res.advice);
}

static void test_worst_wins() {
    // CO2 хороший, но пыль плохая — итог «плохо» из-за пыли.
    Readings r;
    r.co2Ppm = 600; r.pm25 = 50; r.temperatureC = 22;
    Result res = evaluate(r);
    TEST_ASSERT_EQUAL(Level::Bad, res.overall);
    TEST_ASSERT_EQUAL(Param::Pm25, res.worst);
    TEST_ASSERT_EQUAL_FLOAT(50.0f, res.worstValue);
    TEST_ASSERT_EQUAL_STRING("Закрыть окно, включить очиститель", res.advice);
}

static void test_tie_prefers_co2() {
    // CO2 и влажность одинаково «умеренно» — главным считается CO2.
    Readings r;
    r.co2Ppm = 1000; r.humidityPct = 35;
    Result res = evaluate(r);
    TEST_ASSERT_EQUAL(Level::Moderate, res.overall);
    TEST_ASSERT_EQUAL(Param::Co2, res.worst);
    TEST_ASSERT_EQUAL_STRING("Проветрить", res.advice);
}

static void test_missing_sensor_ignored() {
    // SPS30 не ответил (pm25 = NAN): оценка по остальным, без ошибки.
    Readings r;
    r.co2Ppm = 1350;
    Result res = evaluate(r);
    TEST_ASSERT_EQUAL(Level::Bad, res.overall);
    TEST_ASSERT_EQUAL(Param::Co2, res.worst);
}

static void test_band_advice_direction() {
    Readings hot;
    hot.temperatureC = 28;
    TEST_ASSERT_EQUAL_STRING("Жарко: проветрить", evaluate(hot).advice);

    Readings dry;
    dry.humidityPct = 25;
    TEST_ASSERT_EQUAL_STRING("Сухо: включить увлажнитель", evaluate(dry).advice);
}

static void test_custom_thresholds() {
    // Пороги меняются в настройках: строже по CO2.
    Thresholds strict;
    strict.co2 = {600.0f, 900.0f};
    Readings r;
    r.co2Ppm = 950;
    TEST_ASSERT_EQUAL(Level::Bad, evaluate(r, strict).overall);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_co2_boundaries);
    RUN_TEST(test_temperature_band);
    RUN_TEST(test_nan_is_unknown);
    RUN_TEST(test_no_data);
    RUN_TEST(test_all_good);
    RUN_TEST(test_worst_wins);
    RUN_TEST(test_tie_prefers_co2);
    RUN_TEST(test_missing_sensor_ignored);
    RUN_TEST(test_band_advice_direction);
    RUN_TEST(test_custom_thresholds);
    return UNITY_END();
}

// На компьютере программа начинается с main(), на плате — с setup().
#ifdef ARDUINO
#include <Arduino.h>
void setup() {
    delay(2000);  // дать монитору подключиться
    runAll();
}
void loop() {}
#else
int main() {
    return runAll();
}
#endif
