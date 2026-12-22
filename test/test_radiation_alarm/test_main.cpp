// =============================================================================
//  Тесты тревоги по радиации (lib/aegis_logic/radiation_alarm)
// =============================================================================
//  Запуск на компьютере:  pio test -e native -f test_radiation_alarm
//  Запуск на плате:       pio test -e aegisdesk -f test_radiation_alarm
//  Время «подаём руками»: шаг 1 секунда, как у RadSens.
// =============================================================================

#include <unity.h>

#include "radiation_alarm.h"

using namespace radiation;

void setUp() {}
void tearDown() {}

static constexpr uint32_t SEC = 1000;
static constexpr uint32_t MIN = 60 * SEC;

// Подаёт одно и то же значение каждую секунду в течение durationMs.
// Возвращает первое событие, отличное от None (или None).
static Event feed(Alarm& a, uint32_t& now, uint32_t durationMs, float value, float baseline) {
    Event first = Event::None;
    for (uint32_t t = 0; t < durationMs; t += SEC) {
        Event e = a.update(now, value, baseline);
        if (first == Event::None && e != Event::None) {
            first = e;
        }
        now += SEC;
    }
    return first;
}

static void test_threshold() {
    Alarm a;
    TEST_ASSERT_EQUAL_FLOAT(30.0f, a.threshold(NAN));   // фона ещё нет
    TEST_ASSERT_EQUAL_FLOAT(30.0f, a.threshold(12.0f)); // 2x12 = 24 < 30
    TEST_ASSERT_EQUAL_FLOAT(40.0f, a.threshold(20.0f)); // 2x20 = 40
}

static void test_short_spike_ignored() {
    // Всплеск 80 мкР/ч на 2 минуты — меньше 3 минут, тревоги нет.
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 10 * MIN, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 2 * MIN, 80.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_sustained_raises_alarm() {
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 1 * MIN, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::AlarmStarted, feed(a, now, 4 * MIN, 50.0f, 15.0f));
    TEST_ASSERT_TRUE(a.active());
}

static void test_clear_after_hold() {
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 4 * MIN, 50.0f, 15.0f);   // тревога
    TEST_ASSERT_TRUE(a.active());
    // Минута в норме — ещё рано давать отбой.
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 1 * MIN, 15.0f, 15.0f));
    TEST_ASSERT_TRUE(a.active());
    // Ещё 3 минуты в норме — отбой.
    TEST_ASSERT_EQUAL(Event::AlarmCleared, feed(a, now, 3 * MIN, 15.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_dip_restarts_countdown() {
    // 2 мин выше, 1 с ниже, 2 мин выше: подряд нет 3 минут — тревоги нет.
    Alarm a;
    uint32_t now = 0;
    feed(a, now, 2 * MIN, 50.0f, 15.0f);
    feed(a, now, 1 * SEC, 15.0f, 15.0f);
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 2 * MIN, 50.0f, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_nan_does_not_trigger() {
    Alarm a;
    uint32_t now = 0;
    TEST_ASSERT_EQUAL(Event::None, feed(a, now, 10 * MIN, NAN, 15.0f));
    TEST_ASSERT_FALSE(a.active());
}

static void test_millis_overflow() {
    // Отсчёт начинается за 1 минуту до переполнения millis() (через 49 суток).
    Alarm a;
    uint32_t now = 0xFFFFFFFFu - MIN;
    TEST_ASSERT_EQUAL(Event::AlarmStarted, feed(a, now, 4 * MIN, 50.0f, 15.0f));
}

// --- Собственный фон --------------------------------------------------------------

static void test_baseline_warmup() {
    Baseline b;  // окно 24 ч, прогрев 1 ч
    b.add(15.0f, 30 * MIN);
    TEST_ASSERT_TRUE(isnan(b.value()));   // полчаса — ещё рано
    b.add(15.0f, 30 * MIN);
    TEST_ASSERT_EQUAL_FLOAT(15.0f, b.value());
}

static void test_baseline_is_mean() {
    // Первые сутки — обычное среднее: час по 10 и час по 20 = 15.
    Baseline b;
    b.add(10.0f, 60 * MIN);
    b.add(20.0f, 60 * MIN);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 15.0f, b.value());
}

static void test_baseline_follows_slowly() {
    // Сутки по 10, потом час по 20: фон сдвинулся мало (около 10.4).
    Baseline b;
    for (int h = 0; h < 24; ++h) b.add(10.0f, 60 * MIN);
    b.add(20.0f, 60 * MIN);
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 10.42f, b.value());
    TEST_ASSERT_EQUAL_UINT32(24UL * 60 * MIN, b.collectedMs());
}

static void test_baseline_skips_nan() {
    Baseline b;
    b.add(NAN, 2 * 60 * MIN);
    TEST_ASSERT_EQUAL_UINT32(0, b.collectedMs());
}

static void test_baseline_restore() {
    // Сохранили фон 12 за 5 часов — после перезагрузки он сразу рабочий.
    Baseline b;
    TEST_ASSERT_TRUE(b.restore(12.0f, 5 * 60 * MIN));
    TEST_ASSERT_EQUAL_FLOAT(12.0f, b.value());
    b.add(24.0f, 60 * MIN);  // дальше учится как обычно: (12*5+24)/6 = 14
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 14.0f, b.value());
    Baseline bad;
    TEST_ASSERT_FALSE(bad.restore(NAN, 60 * MIN));
    TEST_ASSERT_FALSE(bad.restore(-1.0f, 60 * MIN));
    TEST_ASSERT_TRUE(isnan(bad.value()));
}

static void test_tube_silence() {
    TubeWatch w(15 * 60000UL);
    TEST_ASSERT_EQUAL(TubeEvent::None, w.update(1000, 0));
    TEST_ASSERT_EQUAL(TubeEvent::None, w.update(1000 + 14 * 60000UL, 0));
    TEST_ASSERT_TRUE(w.ok());
    TEST_ASSERT_EQUAL(TubeEvent::Failed, w.update(1000 + 15 * 60000UL, 0));
    TEST_ASSERT_FALSE(w.ok());
    TEST_ASSERT_EQUAL(TubeEvent::None, w.update(1000 + 16 * 60000UL, 0));  // одно сообщение
    TEST_ASSERT_EQUAL(TubeEvent::Recovered, w.update(1000 + 17 * 60000UL, 2));
    TEST_ASSERT_TRUE(w.ok());
}

static void test_tube_pulses_keep_alive() {
    TubeWatch w(15 * 60000UL);
    for (uint32_t m = 0; m < 60; ++m) {
        TEST_ASSERT_EQUAL(TubeEvent::None, w.update(m * 60000UL, m % 10 == 0 ? 1 : 0));
    }
    TEST_ASSERT_TRUE(w.ok());
}

static void test_tube_reset_after_module_return() {
    // Модуля не было 20 минут: первое чтение с нулём импульсов — не отказ трубки.
    TubeWatch w(15 * 60000UL);
    w.update(1000, 3);
    const uint32_t back = 1000 + 20 * 60000UL;
    w.reset(back);
    TEST_ASSERT_EQUAL(TubeEvent::None, w.update(back + 1000, 0));
    TEST_ASSERT_TRUE(w.ok());
    TEST_ASSERT_EQUAL(TubeEvent::Failed, w.update(back + 15 * 60000UL, 0));
}

static void test_module_lost_and_returned() {
    ModuleWatch w(5 * 60000UL);
    TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(1000, true, true));
    TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(1000 + 4 * 60000UL, false, false));
    TEST_ASSERT_EQUAL(ModuleEvent::Lost, w.update(1000 + 5 * 60000UL, false, false));
    TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(1000 + 9 * 60000UL, false, false));  // одно сообщение
    // Отзывается по адресу, но показаний нет — ещё не вернулся.
    TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(1000 + 10 * 60000UL, true, false));
    TEST_ASSERT_EQUAL(ModuleEvent::Returned, w.update(1000 + 11 * 60000UL, true, true));
    TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(1000 + 12 * 60000UL, true, true));
}

static void test_module_never_connected_is_silent() {
    ModuleWatch w(5 * 60000UL);
    for (uint32_t m = 0; m < 60; ++m) TEST_ASSERT_EQUAL(ModuleEvent::None, w.update(m * 60000UL, false, false));
    TEST_ASSERT_FALSE(w.seen());
}

static void test_gap_restarts_hold() {
    // Выше порога, потом модуль пропал на 10 минут: одно чтение после
    // возврата — ещё не «3 минуты подряд».
    Alarm a;
    a.update(0, 50.0f, 15.0f);
    a.dataGap();
    TEST_ASSERT_EQUAL(Event::None, a.update(10 * MIN, 50.0f, 15.0f));
    TEST_ASSERT_EQUAL(Event::AlarmStarted, a.update(13 * MIN, 50.0f, 15.0f));
}

static int runAll() {
    UNITY_BEGIN();
    RUN_TEST(test_threshold);
    RUN_TEST(test_short_spike_ignored);
    RUN_TEST(test_sustained_raises_alarm);
    RUN_TEST(test_clear_after_hold);
    RUN_TEST(test_dip_restarts_countdown);
    RUN_TEST(test_nan_does_not_trigger);
    RUN_TEST(test_millis_overflow);
    RUN_TEST(test_baseline_warmup);
    RUN_TEST(test_baseline_is_mean);
    RUN_TEST(test_baseline_follows_slowly);
    RUN_TEST(test_baseline_skips_nan);
    RUN_TEST(test_baseline_restore);
    RUN_TEST(test_tube_silence);
    RUN_TEST(test_tube_pulses_keep_alive);
    RUN_TEST(test_tube_reset_after_module_return);
    RUN_TEST(test_module_lost_and_returned);
    RUN_TEST(test_module_never_connected_is_silent);
    RUN_TEST(test_gap_restarts_hold);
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
