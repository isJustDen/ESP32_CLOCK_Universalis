// =============================================================================
//  Тесты разбора погоды, курсов и крипты (lib/aegis_logic/net_data)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_net_data
//  Запуск на плате:       pio test -e aegisdesk -f test_net_data
//  Ответы ниже — сокращённые настоящие ответы серверов (формат как в v1).
// =============================================================================

#include <string.h>
#include <unity.h>

#include "net_data.h"

using namespace net_data;

void setUp() {}
void tearDown() {}

static const char WEATHER_OK[] =
    R"({"coord":{"lon":69.16,"lat":54.88},)"
    R"("weather":[{"id":804,"main":"Clouds","description":"пасмурно","icon":"04n"}],)"
    R"("main":{"temp":13.21,"feels_like":12.15,"pressure":1015,"humidity":60},)"
    R"("wind":{"speed":5.42,"deg":241,"gust":13.23},"clouds":{"all":100},)"
    R"("sys":{"country":"KZ","sunrise":1779491054,"sunset":1779550573},)"
    R"("timezone":18000,"name":"Петропавловск","cod":200})";

static void test_weather_ok() {
    Weather w;
    TEST_ASSERT_TRUE(parseWeather(WEATHER_OK, strlen(WEATHER_OK), w));
    TEST_ASSERT_TRUE(w.valid);
    TEST_ASSERT_EQUAL_STRING("Петропавловск", w.city);
    TEST_ASSERT_EQUAL_STRING("пасмурно", w.description);
    TEST_ASSERT_EQUAL_STRING("04n", w.icon);
    TEST_ASSERT_EQUAL_FLOAT(13.21f, w.tempC);
    TEST_ASSERT_EQUAL_FLOAT(60.0f, w.humidityPct);
    TEST_ASSERT_EQUAL(241, w.windDeg);
    TEST_ASSERT_EQUAL(100, w.cloudsPct);
    TEST_ASSERT_EQUAL(18000, w.tzOffsetSec);
    TEST_ASSERT_TRUE(w.sunrise == 1779491054LL);
}

static void test_weather_city_not_found() {
    static const char json[] = R"({"cod":"404","message":"city not found"})";
    Weather w;
    const char* err = nullptr;
    TEST_ASSERT_FALSE(parseWeather(json, strlen(json), w, &err));
    TEST_ASSERT_FALSE(w.valid);
    TEST_ASSERT_EQUAL_STRING("city not found", err);
}

static void test_weather_garbage() {
    Weather w;
    TEST_ASSERT_FALSE(parseWeather("<html>502</html>", 16, w));
}

static void test_currency_cross_rates() {
    static const char json[] =
        R"({"result":"success","time_last_update_unix":1765584151,)"
        R"("rates":{"USD":1,"KZT":500.0,"RUB":80.0,"CNY":7.0,"EUR":0.8}})";
    Currency c;
    TEST_ASSERT_TRUE(parseCurrency(json, strlen(json), c));
    TEST_ASSERT_EQUAL_FLOAT(500.0f, c.usdKzt);
    TEST_ASSERT_EQUAL_FLOAT(625.0f, c.eurKzt);   // 500 / 0.8
    TEST_ASSERT_EQUAL_FLOAT(6.25f, c.rubKzt);    // 500 / 80
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 71.43f, c.cnyKzt);
}

static void test_currency_partial() {
    // Нет рубля — остальное всё равно показываем.
    static const char json[] = R"({"result":"success","rates":{"KZT":500.0,"CNY":7.0}})";
    Currency c;
    TEST_ASSERT_TRUE(parseCurrency(json, strlen(json), c));
    TEST_ASSERT_TRUE(isnan(c.rubKzt));
    TEST_ASSERT_FALSE(isnan(c.cnyKzt));
}

static void test_currency_error() {
    static const char json[] = R"({"result":"error","error-type":"unsupported-code"})";
    Currency c;
    TEST_ASSERT_FALSE(parseCurrency(json, strlen(json), c));
}

static void test_crypto_v3_quotes() {
    static const char json[] =
        R"({"status":{"error_code":0},"data":[)"
        R"({"id":1,"symbol":"BTC","quote":[{"price":43000.5,"percent_change_24h":1.5}]},)"
        R"({"id":52,"symbol":"XRP","quote":[{"price":0.61,"percent_change_24h":-2.25}]}]})";
    Crypto c;
    TEST_ASSERT_TRUE(parseCryptoQuotes(json, strlen(json), c));
    TEST_ASSERT_TRUE(c.valid);
    TEST_ASSERT_EQUAL_FLOAT(43000.5f, c.coins[0].priceUsd);   // BTC
    TEST_ASSERT_EQUAL_FLOAT(-2.25f, c.coins[3].change24hPct); // XRP
    TEST_ASSERT_TRUE(isnan(c.coins[1].priceUsd));             // ETH не пришёл
}

static void test_crypto_v2_quotes() {
    static const char json[] =
        R"({"data":[{"id":1027,"quote":{"USD":{"price":2300.0,"percent_change_24h":0.5}}}]})";
    Crypto c;
    TEST_ASSERT_TRUE(parseCryptoQuotes(json, strlen(json), c));
    TEST_ASSERT_EQUAL_FLOAT(2300.0f, c.coins[1].priceUsd);
}

static void test_crypto_api_error() {
    static const char json[] =
        R"({"status":{"error_code":1002,"error_message":"API key missing."}})";
    Crypto c;
    const char* err = nullptr;
    TEST_ASSERT_FALSE(parseCryptoQuotes(json, strlen(json), c, &err));
    TEST_ASSERT_EQUAL_STRING("API key missing.", err);
}

static void test_fear_greed_and_altseason() {
    static const char fg[] = R"({"data":{"value":22,"value_classification":"Extreme fear"}})";
    static const char alt[] = R"({"data":{"altcoin_index":34}})";
    Crypto c;
    TEST_ASSERT_TRUE(parseFearGreed(fg, strlen(fg), c));
    TEST_ASSERT_TRUE(parseAltcoinIndex(alt, strlen(alt), c));
    TEST_ASSERT_EQUAL(22, c.fearGreed);
    TEST_ASSERT_EQUAL_STRING("Сильный страх", fearGreedRu(c.fearGreedText));
    TEST_ASSERT_EQUAL(34, c.altcoinIndex);
}

static void test_wind_direction() {
    TEST_ASSERT_EQUAL_STRING("С", windDirection(0));
    TEST_ASSERT_EQUAL_STRING("С", windDirection(22));
    TEST_ASSERT_EQUAL_STRING("СВ", windDirection(23));
    TEST_ASSERT_EQUAL_STRING("В", windDirection(90));
    TEST_ASSERT_EQUAL_STRING("ЮЗ", windDirection(241));
    TEST_ASSERT_EQUAL_STRING("СЗ", windDirection(337));
    TEST_ASSERT_EQUAL_STRING("С", windDirection(338));
    TEST_ASSERT_EQUAL_STRING("С", windDirection(360));
    TEST_ASSERT_EQUAL_STRING("—", windDirection(-1));
}

static void test_url_encode() {
    char buf[64];
    urlEncode("New York", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("New%20York", buf);
    urlEncode("Петро", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("%D0%9F%D0%B5%D1%82%D1%80%D0%BE", buf);
    urlEncode("Almaty,KZ", buf, sizeof(buf));
    TEST_ASSERT_EQUAL_STRING("Almaty,KZ", buf);
    // Маленький буфер: обрезаем, не ломая %XX посередине.
    char small[6];
    urlEncode("Петро", small, sizeof(small));
    TEST_ASSERT_EQUAL_STRING("%D0", small);
}

static void test_pressure() {
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 761.3f, hpaToMmHg(1015.0f));
}

// Прогноз: пояс UTC+5. Первая точка 2026-12-14 22:00 местного (17:00 UTC),
// дальше по 3 часа: 15-го — 8 точек, 16-го — одна.
static void test_forecast_days() {
    const char* json =
        "{\"cod\":\"200\",\"list\":["
        "{\"dt\":1797267600,\"main\":{\"temp\":-10},\"pop\":0},"      // 14.12 22:00
        "{\"dt\":1797278400,\"main\":{\"temp\":-12},\"pop\":0.1},"    // 15.12 01:00
        "{\"dt\":1797289200,\"main\":{\"temp\":-14},\"pop\":0.2},"
        "{\"dt\":1797300000,\"main\":{\"temp\":-13},\"pop\":0.6},"
        "{\"dt\":1797310800,\"main\":{\"temp\":-8},\"pop\":0.3},"
        "{\"dt\":1797321600,\"main\":{\"temp\":-6},\"pop\":0},"
        "{\"dt\":1797332400,\"main\":{\"temp\":-7},\"pop\":0},"
        "{\"dt\":1797343200,\"main\":{\"temp\":-9},\"pop\":0},"
        "{\"dt\":1797354000,\"main\":{\"temp\":-11},\"pop\":0},"     // 15.12 22:00
        "{\"dt\":1797364800,\"main\":{\"temp\":-15},\"pop\":0.9}"     // 16.12 01:00
        "],\"city\":{\"name\":\"X\",\"timezone\":18000}}";
    Forecast f;
    TEST_ASSERT_TRUE(parseForecast(json, strlen(json), f));
    TEST_ASSERT_EQUAL(18000, f.tzOffsetSec);
    TEST_ASSERT_EQUAL_INT64(1797267600, f.hours[0].time);
    TEST_ASSERT_EQUAL(10, f.hours[1].popPct);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -9.0f, f.hours[7].tempC);
    // Сегодня (14-е) пропущено, days[0] — 15-е.
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -14.0f, f.days[0].minC);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -6.0f, f.days[0].maxC);
    TEST_ASSERT_EQUAL(60, f.days[0].popPct);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -15.0f, f.days[1].minC);
    TEST_ASSERT_EQUAL(90, f.days[1].popPct);
    TEST_ASSERT_TRUE(isnan(f.days[2].minC));
}

static void test_forecast_error() {
    const char* json = "{\"cod\":\"401\",\"message\":\"Invalid API key\"}";
    Forecast f;
    const char* err = nullptr;
    TEST_ASSERT_FALSE(parseForecast(json, strlen(json), f, &err));
    TEST_ASSERT_EQUAL_STRING("Invalid API key", err);
}

static void test_air_pollution() {
    const char* json =
        "{\"coord\":{\"lon\":76.9,\"lat\":43.2},\"list\":[{\"main\":{\"aqi\":4},"
        "\"components\":{\"co\":700,\"pm2_5\":58.3,\"pm10\":71.0},\"dt\":1797267600}]}";
    OutdoorAir a;
    TEST_ASSERT_TRUE(parseAirPollution(json, strlen(json), a));
    TEST_ASSERT_EQUAL(4, a.aqi);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 58.3f, a.pm25);
    const char* bad = "{\"cod\":401,\"message\":\"Invalid API key\"}";
    const char* err = nullptr;
    TEST_ASSERT_FALSE(parseAirPollution(bad, strlen(bad), a, &err));
    TEST_ASSERT_EQUAL_STRING("Invalid API key", err);
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_weather_ok);
    RUN_TEST(test_weather_city_not_found);
    RUN_TEST(test_weather_garbage);
    RUN_TEST(test_currency_cross_rates);
    RUN_TEST(test_currency_partial);
    RUN_TEST(test_currency_error);
    RUN_TEST(test_crypto_v3_quotes);
    RUN_TEST(test_crypto_v2_quotes);
    RUN_TEST(test_crypto_api_error);
    RUN_TEST(test_fear_greed_and_altseason);
    RUN_TEST(test_wind_direction);
    RUN_TEST(test_url_encode);
    RUN_TEST(test_pressure);
    RUN_TEST(test_forecast_days);
    RUN_TEST(test_forecast_error);
    RUN_TEST(test_air_pollution);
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
