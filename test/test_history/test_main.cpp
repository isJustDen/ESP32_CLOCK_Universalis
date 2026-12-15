// =============================================================================
//  Тесты истории показаний (lib/aegis_logic/history)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_history
//  Запуск на плате:       pio test -e aegisdesk -f test_history
// =============================================================================

#include <math.h>
#include <unity.h>

#include "history.h"

using namespace history;

void setUp() {}
void tearDown() {}

static const uint32_t T0 = 1767225600;  // 01.01.2026 00:00 UTC, делится на 300

static void test_encode_decode() {
    TEST_ASSERT_EQUAL_INT16(215, encode(21.54f, Temp));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 21.5f, decode(215, Temp));
    TEST_ASSERT_EQUAL_INT16(812, encode(812.4f, Co2));
    TEST_ASSERT_EQUAL_INT16(NONE, encode(NAN, Co2));
    TEST_ASSERT_EQUAL_INT16(NONE, encode(99999.0f, Co2));  // не влезает — «нет данных»
    TEST_ASSERT_TRUE(isnan(decode(NONE, Rad)));
}

static void test_averager() {
    Averager a;
    Point p;
    float v[METRIC_COUNT] = {800, 10, 22, 40, 100, NAN};
    TEST_ASSERT_FALSE(a.add(T0 + 10, v));
    v[Co2] = 900;
    TEST_ASSERT_FALSE(a.add(T0 + 200, v));
    TEST_ASSERT_FALSE(a.take(p));             // 5-минутка ещё идёт
    TEST_ASSERT_TRUE(a.add(T0 + 300, v));     // началась следующая
    TEST_ASSERT_TRUE(a.take(p));
    TEST_ASSERT_EQUAL_UINT32(T0, p.time);
    TEST_ASSERT_EQUAL_INT16(850, p.value[Co2]);
    TEST_ASSERT_EQUAL_INT16(220, p.value[Temp]);
    TEST_ASSERT_EQUAL_INT16(NONE, p.value[Rad]);  // радиации не было
    TEST_ASSERT_FALSE(a.take(p));                 // отдаётся один раз
}

static void test_averager_empty_slot() {
    Averager a;
    Point p;
    const float none[METRIC_COUNT] = {NAN, NAN, NAN, NAN, NAN, NAN};
    a.add(T0, none);
    TEST_ASSERT_FALSE(a.add(T0 + 300, none));  // пустая 5-минутка точку не даёт
    TEST_ASSERT_FALSE(a.take(p));
}

static void test_ring_wraps() {
    static Point store[4];
    Ring r(store, 4);
    for (uint32_t i = 0; i < 6; ++i) {
        Point p = {T0 + i * STEP_S, {}};
        p.value[Co2] = static_cast<int16_t>(i);
        r.push(p);
    }
    TEST_ASSERT_EQUAL(4, r.size());
    TEST_ASSERT_EQUAL_INT16(2, r.at(0).value[Co2]);  // самые старые вытеснены
    TEST_ASSERT_EQUAL_INT16(5, r.at(3).value[Co2]);
}

static void test_ring_time_back() {
    static Point store[8];
    Ring r(store, 8);
    r.push({T0, {}});
    r.push({T0 + STEP_S, {}});
    r.push({T0, {}});                       // чуть назад — пропуск
    TEST_ASSERT_EQUAL(2, r.size());
    r.push({T0 - 2 * 24 * 3600, {}});       // на двое суток назад — всё заново
    TEST_ASSERT_EQUAL(1, r.size());
}

static void test_file_check() {
    FileHeader h = {FILE_MAGIC, 10};
    TEST_ASSERT_EQUAL(10, pointsInFile(h, sizeof(h) + 10 * sizeof(Point), CAPACITY));
    TEST_ASSERT_EQUAL(0, pointsInFile(h, sizeof(h) + 9 * sizeof(Point), CAPACITY));  // обрезан
    h.magic = 0;
    TEST_ASSERT_EQUAL(0, pointsInFile(h, sizeof(h) + 10 * sizeof(Point), CAPACITY));
}

static void test_day_summary() {
    Point buf[8];
    Ring ring(buf, 8);
    // Вчера две точки, сегодня одна. Температура хранится в 0,1 °C.
    Point a = {T0, {800, NONE, -55, 40, 100, 120}};
    Point b = {T0 + 300, {1200, 10, -45, 50, 110, 130}};
    Point c = {T0 + 86400, {600, 5, 20, 45, 90, 110}};
    ring.push(a);
    ring.push(b);
    ring.push(c);
    DayRecord d;
    TEST_ASSERT_TRUE(daySummary(ring, T0, T0 + 86400, 20260101, d));
    TEST_ASSERT_EQUAL_UINT32(20260101, d.date);
    TEST_ASSERT_EQUAL_INT16(800, d.min[Co2]);
    TEST_ASSERT_EQUAL_INT16(1000, d.avg[Co2]);
    TEST_ASSERT_EQUAL_INT16(1200, d.max[Co2]);
    TEST_ASSERT_EQUAL_INT16(10, d.min[Pm25]);   // NONE не считается
    TEST_ASSERT_EQUAL_INT16(-50, d.avg[Temp]);  // -5,0 °C
    TEST_ASSERT_FALSE(daySummary(ring, T0 + 2 * 86400, T0 + 3 * 86400, 20260103, d));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_encode_decode);
    RUN_TEST(test_averager);
    RUN_TEST(test_averager_empty_slot);
    RUN_TEST(test_ring_wraps);
    RUN_TEST(test_ring_time_back);
    RUN_TEST(test_file_check);
    RUN_TEST(test_day_summary);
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
