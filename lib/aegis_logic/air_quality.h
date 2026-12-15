// =============================================================================
//  air_quality — оценка воздуха в помещении: итог и совет
// =============================================================================
//  Что делает:
//    Получает последние показания (CO2, PM2.5, индексы VOC и NOx,
//    температура, влажность) и выдаёт одну оценку: «хорошо», «умеренно»
//    или «плохо», плюс что именно хуже всего и что делать.
//    Пример: «Плохо: CO2 1350 ppm, проветрить».
//
//  Почему так:
//    - Итог = худший из показателей, как в индексах качества воздуха:
//      если CO2 в норме, а пыль плохая, воздух плохой.
//    - Чистая логика, без Arduino и без датчиков. Поэтому лежит в lib/,
//      а не в src/: её можно проверить тестами на компьютере
//      (pio test -e native) за секунду, без платы.
//    - Пороги — отдельная структура. Значения по умолчанию из ТЗ,
//      позже они будут меняться в настройках без перепрошивки.
//
//  С чем связан:
//    Таблица «Оценка помещения» в ТЗ. На этапе 3 задача датчиков
//    будет вызывать evaluate(), а экран и лента — показывать результат.
//
//  Как проверить:
//    test/test_air_quality: все пороги и граничные случаи.
// =============================================================================
#pragma once

#include <math.h>

namespace air_quality {

// Уровень оценки. Порядок важен: чем больше число, тем хуже.
// Это позволяет сравнивать уровни обычным «>».
enum class Level {
    Unknown  = 0,  // нет ни одного показания (датчики ещё греются)
    Good     = 1,
    Moderate = 2,
    Bad      = 3,
};

// Какой показатель определил итог.
enum class Param {
    None,
    Co2,
    Pm25,
    VocIndex,
    NoxIndex,
    Temperature,
    Humidity,
};

// Показания. Если датчик не ответил или ещё не готов, ставим NAN
// («не число»): такой показатель просто не участвует в оценке.
struct Readings {
    float co2Ppm       = NAN;
    float pm25         = NAN;   // мкг/м3
    float vocIndex     = NAN;   // 1..500, 100 = обычный уровень этого помещения
    float noxIndex     = NAN;   // 1..500
    float temperatureC = NAN;
    float humidityPct  = NAN;
};

// Порог «больше — хуже» (CO2, PM2.5, VOC, NOx).
// value < goodBelow             -> хорошо
// goodBelow <= value <= badAbove -> умеренно
// value > badAbove              -> плохо
struct UpperLimit {
    float goodBelow;
    float badAbove;
};

// Порог «коридор» (температура, влажность).
// В [goodMin, goodMax]       -> хорошо
// В [okMin, okMax], но не выше -> умеренно
// Вне [okMin, okMax]         -> плохо
struct Band {
    float goodMin;
    float goodMax;
    float okMin;
    float okMax;
};

// Пороги по умолчанию — таблица «Оценка помещения» из ТЗ.
struct Thresholds {
    UpperLimit co2  {800.0f, 1200.0f};
    UpperLimit pm25 {15.0f, 35.0f};     // 15 = суточный ориентир ВОЗ 2021
    UpperLimit voc  {150.0f, 250.0f};
    UpperLimit nox  {20.0f, 150.0f};    // предварительно, уточним по истории
    Band temperature{20.0f, 24.0f, 18.0f, 26.0f};
    Band humidity   {40.0f, 60.0f, 30.0f, 70.0f};
};

// Результат оценки.
struct Result {
    Level overall = Level::Unknown;  // итог
    Param worst   = Param::None;     // какой показатель хуже всех
    float worstValue = NAN;          // его значение
    const char* advice = "";         // совет по-русски, UTF-8
};

// Оценка одного показателя «больше — хуже». NAN -> Unknown.
Level rateUpper(float value, const UpperLimit& limit);

// Оценка одного показателя «коридор». NAN -> Unknown.
Level rateBand(float value, const Band& band);

// Главная функция: итог по всем показателям.
// При равенстве уровней побеждает показатель, который важнее для здоровья:
// CO2, затем PM2.5, VOC, NOx, температура, влажность.
Result evaluate(const Readings& r, const Thresholds& t = Thresholds{});

// Название уровня по-русски: «Хорошо», «Умеренно», «Плохо», «Нет данных».
const char* levelName(Level level);

// То же по-английски: уровень и совет (для экрана и веба на английском).
const char* levelNameEn(Level level);
const char* adviceEn(const Result& r, const Thresholds& t = Thresholds{});

}  // namespace air_quality
