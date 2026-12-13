// =============================================================================
//  audio_dsp — обработка звука без железа: микрофон, конец фразы, WAV, станции
// =============================================================================
//  Что делает:
//    Decimator      — 48 кГц от микрофона -> 16 кГц, 16 бит (столько нужно
//                     распознаванию речи; в 3 раза меньше данных по Wi-Fi).
//    levelDb        — громкость кусочка звука в дБ (0 = максимум, -90 = тишина).
//    PhraseDetector — понимает, когда ты начал и закончил говорить:
//                     запись останавливается сама после паузы.
//    writeWavHeader — заголовок WAV-файла: сервер голоса принимает WAV.
//    parseStations  — список радиостанций из строки настройки
//                     «Имя|адрес;Имя|адрес».
//
//  Почему так:
//    - Микрофон работает на 48 кГц: у него общий такт с усилителем
//      (так разведена плата), а усилитель играет музыку на 48 кГц.
//      Поэтому частоту понижаем программно: фильтр нижних частот (иначе
//      высокие частоты «заворачиваются» в слышимый шум) и берём каждый
//      третий отсчёт.
//    - Порог речи не фиксированный: первые 0,3 с запись слушает фон комнаты
//      и считает речью то, что на 12 дБ громче фона. Так одинаково работает
//      и в тишине, и при включённом вентиляторе.
//    - Чистая логика без Arduino: проверяется тестами на компьютере.
//
//  С чем связан:
//    services/audio (запись, радио), services/voice, test/test_audio_dsp.
//
//  Как проверить:
//    pio test -e native -f test_audio_dsp (нужен gcc) или сборка тестов
//    под плату: pio test -e aegisdesk --without-uploading --without-testing.
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace audio_dsp {

// --- Понижение частоты 48 кГц -> 16 кГц -----------------------------------------------
class Decimator {
public:
    // gainShift: на сколько бит сдвинуть 32-битный отсчёт INMP441, чтобы
    // получить 16 бит. Микрофон тихий: 14 = усиление в 4 раза против «честных» 16.
    explicit Decimator(int gainShift = 14);

    // in — отсчёты одного канала 48 кГц (32 бита, как их отдаёт I2S),
    // out — сюда пишутся 16-битные отсчёты 16 кГц, не больше outMax.
    // Возвращает число записанных отсчётов (примерно n / 3).
    size_t process(const int32_t* in, size_t n, int16_t* out, size_t outMax);

    void reset();

private:
    static constexpr int TAPS = 31;
    float coef_[TAPS];
    float hist_[TAPS] = {};
    int pos_ = 0;
    int phase_ = 0;
    float scale_;
};

// Громкость в дБ относительно максимума 16 бит. Пустой кусок или тишина — -90.
float levelDb(const int16_t* samples, size_t n);

// --- Начало и конец фразы ---------------------------------------------------------
class PhraseDetector {
public:
    enum class State {
        Calibrating,  // первые 0,3 с: слушаем фон комнаты
        Waiting,      // ждём, когда начнёшь говорить
        Speaking,     // идёт речь
        Done,         // фраза закончилась (пауза после речи)
        NoSpeech,     // так ничего и не сказал
        TooLong,      // говорил дольше максимума — отдаём что есть
    };

    struct Config {
        uint32_t calibrateMs = 300;
        float marginDb = 12.0f;      // речь = фон + столько дБ
        float minThresholdDb = -55.0f;
        uint32_t silenceEndMs = 900;  // пауза, после которой фраза закончена
        uint32_t minSpeechMs = 250;   // короче — щелчок, а не слово
        uint32_t waitMaxMs = 5000;    // столько ждём начала речи
        uint32_t maxMs = 8000;        // самая длинная фраза
    };

    PhraseDetector();
    explicit PhraseDetector(const Config& cfg);

    // Скормить следующий кусок: его громкость и длительность.
    State update(float frameDb, uint32_t frameMs);

    State state() const { return state_; }
    float thresholdDb() const { return threshold_; }

private:
    Config cfg_;
    State state_ = State::Calibrating;
    uint32_t elapsed_ = 0;
    uint32_t speechMs_ = 0;
    uint32_t silenceMs_ = 0;
    float noiseSum_ = 0;
    int noiseFrames_ = 0;
    float threshold_ = 0;
};

// --- WAV ---------------------------------------------------------------------------
static constexpr size_t WAV_HEADER_SIZE = 44;

// Заголовок WAV для 16-битного моно звука.
void writeWavHeader(uint8_t* out, uint32_t sampleRate, uint32_t dataBytes);

// --- Радиостанции -------------------------------------------------------------------
struct Station {
    char name[32];
    char url[160];
};

static constexpr int MAX_STATIONS = 12;

// Разобрать «Имя|адрес;Имя|адрес». Пустые и битые записи пропускаются.
// Возвращает число станций.
int parseStations(const char* text, Station* out, int maxCount);

// Станции по умолчанию (если настройка radio пустая), в том же формате.
extern const char* const DEFAULT_STATIONS;

}  // namespace audio_dsp
