// =============================================================================
//  history — история показаний за неделю (без железа, с тестами)
// =============================================================================
//  Что делает:
//    - Копит показания датчиков за 5 минут и выдаёт одну точку со средними.
//    - Хранит последние 7 суток точек по кругу: новая точка вытесняет
//      самую старую.
//    - Проверяет файл истории при загрузке (метка, версия, размер).
//
//  Почему так:
//    - Шаг 5 минут: на графике за сутки 288 точек — видно и проветривание,
//      и ночь, а неделя занимает всего 2016 * 16 байт = 32 КБ (PSRAM и файл).
//    - Числа хранятся целыми с фиксированной точностью (0,1 °C и т.п.),
//      а «нет данных» — отдельным значением NONE: так файл компактный и
//      одинаковый на любом компьютере.
//    - Время точки — Unix-время (UTC). Пока время неизвестно (нет сети и
//      часов DS3231), точки не пишутся: без времени график бессмыслен.
//
//  С чем связан:
//    src/services/history (задача: снимает показания, сохраняет в LittleFS,
//    отдаёт странице /history), test/test_history.
//
//  Как проверить:
//    pio test -e native -f test_history
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace history {

constexpr uint32_t STEP_S = 300;                        // одна точка на 5 минут
constexpr size_t CAPACITY = 7 * 24 * 3600 / STEP_S;     // 2016 точек = неделя
constexpr int16_t NONE = INT16_MIN;                     // «нет данных»

// Что храним. Порядок важен: по нему строятся графики и JSON.
enum Metric : uint8_t { Co2, Pm25, Temp, Humidity, Voc, Rad, METRIC_COUNT };

struct Point {
    uint32_t time;                 // начало 5-минутки, Unix UTC
    int16_t value[METRIC_COUNT];   // в единицах scale(): CO2 1 ppm, T 0,1 °C...
};
static_assert(sizeof(Point) == 16, "точка 16 байт: от этого зависит файл");

// Во сколько раз значение умножено при хранении (10 = одна цифра после запятой).
int scale(Metric m);
const char* metricKey(Metric m);   // «co2», «pm25»... для JSON

// Число -> хранимое (NAN и выход за пределы int16 -> NONE).
int16_t encode(float v, Metric m);
// Хранимое -> число (NONE -> NAN).
float decode(int16_t v, Metric m);

// Копилка 5-минутки: add() каждые ~10 с, когда 5-минутка сменилась —
// take() отдаёт точку со средними.
class Averager {
public:
    // Добавить показания (NAN — датчик молчит, не учитывается).
    // now — Unix-время. true — началась новая 5-минутка, прошлую можно забрать take().
    bool add(uint32_t now, const float values[METRIC_COUNT]);
    // Точка за закончившуюся 5-минутку. false — в ней не было ни одного показания.
    bool take(Point& out);

private:
    uint32_t slot_ = 0;            // начало текущей 5-минутки
    double sum_[METRIC_COUNT] = {};
    uint16_t n_[METRIC_COUNT] = {};
    Point ready_ = {};
    bool hasReady_ = false;
};

// Кольцо точек на неделю. Память выделяет тот, кто создаёт (PSRAM на плате).
class Ring {
public:
    Ring(Point* storage, size_t capacity) : buf_(storage), cap_(capacity) {}
    void push(const Point& p);
    size_t size() const { return count_; }
    // i = 0 — самая старая точка.
    const Point& at(size_t i) const { return buf_[(head_ + cap_ - count_ + i) % cap_]; }
    void clear() { count_ = 0; head_ = 0; }

private:
    Point* buf_;
    size_t cap_;
    size_t head_ = 0;   // куда писать следующую
    size_t count_ = 0;
};

// --- Файл истории: [заголовок][точки от старой к новой] ---
constexpr uint32_t FILE_MAGIC = 0x31545348;  // "HST1"
struct FileHeader {
    uint32_t magic;
    uint32_t count;
};
// Сколько точек в файле можно прочитать (0 — файл чужой или битый).
size_t pointsInFile(const FileHeader& h, size_t fileSize, size_t capacity);

// --- Архив по дням: минимум, среднее и максимум за сутки (на год) -------------
// Одна запись — 40 байт, год — около 15 КБ. Сутки считаются из недельного
// кольца, когда они закончились: состояние копить не нужно, и перезагрузка
// посреди дня ничего не портит (кольцо само сохраняется в файл).
constexpr size_t DAYS_CAPACITY = 366;

struct DayRecord {
    uint32_t date;                 // местная дата числом ГГГГММДД: 20261215
    int16_t min[METRIC_COUNT];     // в тех же единицах, что Point (NONE — нет данных)
    int16_t avg[METRIC_COUNT];
    int16_t max[METRIC_COUNT];
};
static_assert(sizeof(DayRecord) == 40, "запись дня 40 байт: от этого зависит файл");

// Сводка точек кольца с fromUnix (включительно) до toUnix (не включительно).
// false — в эти сутки не было ни одной точки.
bool daySummary(const Ring& ring, uint32_t fromUnix, uint32_t toUnix, uint32_t date, DayRecord& out);

}  // namespace history
