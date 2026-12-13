// =============================================================================
//  wake_detect — логика слова-активатора без железа (с тестами)
// =============================================================================
//  Что делает:
//    1. Переводит признаки звука (спектр 0..~670) в int8 для нейросети.
//    2. Решает, сказано ли слово: среднее последних ответов нейросети выше
//       порога, плюс пауза после срабатывания, чтобы одно слово не дало
//       два срабатывания подряд.
//    3. Проверяет заголовок модели, загруженной со страницы часов.
//
//  Почему так:
//    - Пересчёт признаков и правило «среднее за окно» — те же, что у
//      microWakeWord, на которых обучаются модели. Иначе обученная модель
//      будет слышать не то, на чём училась.
//    - Отдельно от железа — чтобы проверить тестами на компьютере.
//
//  С чем связан:
//    src/services/wake_word (использует), test/test_wake_detect (тесты).
//
//  Как проверить:
//    pio test -e native -f test_wake_detect
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace wake_detect {

constexpr int FEATURE_SIZE = 40;          // полос спектра на один кусок 10 мс
constexpr int SLICES_BEFORE_DETECT = 100; // 1 с тишины после старта и после срабатывания

// Признак спектра (0..~670) -> int8: 0 -> -128, 666 -> 128 (обрезается до 127).
int8_t quantizeFeature(uint16_t value);

class Detector {
public:
    // cutoff — порог вероятности 0..255, window — сколько последних ответов усреднять (1..10).
    Detector(uint8_t cutoff = 230, uint8_t window = 5) { configure(cutoff, window); }
    void configure(uint8_t cutoff, uint8_t window);
    // Начать заново: забыть ответы, подождать SLICES_BEFORE_DETECT кусков.
    void reset();
    // Вызывать на каждый кусок 10 мс. hasNew — нейросеть дала новый ответ prob.
    // true — слово сказано (после этого детектор сам сбрасывается).
    bool update(bool hasNew, uint8_t prob);
    uint8_t average() const;

private:
    static constexpr int MAX_WINDOW = 10;
    uint8_t probs_[MAX_WINDOW] = {};
    uint8_t cutoff_ = 230;
    uint8_t window_ = 5;
    uint8_t last_ = 0;
    int16_t ignore_ = -SLICES_BEFORE_DETECT;
};

// --- Своя модель в разделе флеш «model» ----------------------------------------
// [заголовок 64 байта][файл .tflite]. Заголовок пишется последним: если
// загрузку оборвали, заголовка нет и часы берут запасную модель.
constexpr uint32_t MODEL_MAGIC = 0x31575741;  // "AWW1"
constexpr size_t HEADER_SIZE = 64;

struct ModelHeader {
    uint32_t magic;
    uint32_t size;    // длина .tflite, байт
    uint32_t crc32;   // контрольная сумма .tflite
    char name[52];    // имя файла без .tflite, например "arkadiy"
};
static_assert(sizeof(ModelHeader) == HEADER_SIZE, "заголовок ровно 64 байта");

// CRC-32 (как в zip). Можно считать кусками: crc = crc32(crc, кусок).
uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len);

// Заголовок годится: метка на месте, размер от 1 КБ до maxSize, имя с нулём на конце.
bool headerValid(const ModelHeader& h, size_t maxSize);

// Имя модели из имени файла: «Arkadiy.tflite» -> «arkadiy». Только латиница,
// цифры и «_», остальное выбрасывается. Пустое -> «custom».
void modelNameFromFile(const char* fileName, char* out, size_t outSize);

}  // namespace wake_detect
