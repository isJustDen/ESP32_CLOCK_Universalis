// audio_dsp.cpp — описание модуля в audio_dsp.h

#include "audio_dsp.h"

#include <math.h>
#include <string.h>

namespace audio_dsp {

// Проверенные русскоязычные потоки (HTTP, MP3/AAC). Список меняется
// командой set radio "Имя|адрес;Имя|адрес".
const char* const DEFAULT_STATIONS =
    "Европа Плюс|http://ep128.hostingradio.ru:8030/ep128;"
    "Маяк|http://icecast-vgtrk.cdnvideo.ru/mayakfm_mp3_128kbps;"
    "Наше Радио|http://nashe1.hostingradio.ru/nashe-128.mp3;"
    "Ретро FM|http://retro.hostingradio.ru:8014/retro320.mp3;"
    "Record|http://radiorecord.hostingradio.ru/rr_main96.aacp;"
    "DFM|http://dfm.hostingradio.ru/dfm96.aacp;"
    "Вести FM|http://icecast-vgtrk.cdnvideo.ru/vestifm_mp3_128kbps;"
    "Шансон|http://chanson.hostingradio.ru:8041/chanson128.mp3";

// --- Decimator ------------------------------------------------------------------------

Decimator::Decimator(int gainShift) : scale_(1.0f / (float)(1L << gainShift)) {
    // Фильтр нижних частот «окно Хэмминга × sinc», срез 7 кГц при 48 кГц.
    // Всё выше 8 кГц (половина от 16 кГц) должно быть подавлено.
    const float fc = 7000.0f / 48000.0f;
    const int mid = TAPS / 2;
    float sum = 0;
    for (int i = 0; i < TAPS; ++i) {
        const int k = i - mid;
        const float sinc = (k == 0) ? 2.0f * fc : sinf(2.0f * (float)M_PI * fc * k) / ((float)M_PI * k);
        const float window = 0.54f - 0.46f * cosf(2.0f * (float)M_PI * i / (TAPS - 1));
        coef_[i] = sinc * window;
        sum += coef_[i];
    }
    for (float& c : coef_) {
        c /= sum;  // усиление 1 на низких частотах
    }
}

void Decimator::reset() {
    memset(hist_, 0, sizeof(hist_));
    pos_ = 0;
    phase_ = 0;
}

size_t Decimator::process(const int32_t* in, size_t n, int16_t* out, size_t outMax) {
    size_t written = 0;
    for (size_t i = 0; i < n; ++i) {
        hist_[pos_] = (float)in[i] * scale_;
        pos_ = (pos_ + 1) % TAPS;
        // Фильтр считаем только для каждого третьего отсчёта: остальные
        // всё равно выбрасываются.
        if (++phase_ < 3) {
            continue;
        }
        phase_ = 0;
        if (written >= outMax) {
            continue;
        }
        float acc = 0;
        int idx = pos_;  // самый старый отсчёт
        for (int t = 0; t < TAPS; ++t) {
            acc += hist_[idx] * coef_[t];
            idx = (idx + 1) % TAPS;
        }
        if (acc > 32767.0f) acc = 32767.0f;
        if (acc < -32768.0f) acc = -32768.0f;
        out[written++] = (int16_t)lrintf(acc);
    }
    return written;
}

// --- Громкость --------------------------------------------------------------------------

float levelDb(const int16_t* samples, size_t n) {
    if (n == 0) {
        return -90.0f;
    }
    double sum = 0;
    for (size_t i = 0; i < n; ++i) {
        sum += (double)samples[i] * samples[i];
    }
    const double rms = sqrt(sum / n);
    if (rms < 1.0) {
        return -90.0f;
    }
    const float db = 20.0f * (float)log10(rms / 32768.0);
    return db < -90.0f ? -90.0f : db;
}

// --- PhraseDetector -----------------------------------------------------------------------

PhraseDetector::PhraseDetector() : PhraseDetector(Config()) {}

PhraseDetector::PhraseDetector(const Config& cfg) : cfg_(cfg), threshold_(cfg.minThresholdDb) {}

PhraseDetector::State PhraseDetector::update(float frameDb, uint32_t frameMs) {
    if (state_ == State::Done || state_ == State::NoSpeech || state_ == State::TooLong) {
        return state_;  // конечные состояния
    }
    elapsed_ += frameMs;

    if (state_ == State::Calibrating) {
        noiseSum_ += frameDb;
        ++noiseFrames_;
        if (elapsed_ >= cfg_.calibrateMs) {
            const float noise = noiseSum_ / noiseFrames_;
            threshold_ = noise + cfg_.marginDb;
            if (threshold_ < cfg_.minThresholdDb) {
                threshold_ = cfg_.minThresholdDb;
            }
            state_ = State::Waiting;
        }
        return state_;
    }

    const bool loud = frameDb >= threshold_;

    if (state_ == State::Waiting) {
        if (loud) {
            speechMs_ += frameMs;
            if (speechMs_ >= cfg_.minSpeechMs) {
                state_ = State::Speaking;
                silenceMs_ = 0;
            }
        } else {
            speechMs_ = 0;  // одиночный щелчок не считается
            if (elapsed_ >= cfg_.waitMaxMs) {
                state_ = State::NoSpeech;
            }
        }
        return state_;
    }

    // Speaking
    if (loud) {
        silenceMs_ = 0;
    } else {
        silenceMs_ += frameMs;
        if (silenceMs_ >= cfg_.silenceEndMs) {
            state_ = State::Done;
            return state_;
        }
    }
    if (elapsed_ >= cfg_.maxMs) {
        state_ = State::TooLong;
    }
    return state_;
}

// --- WAV ---------------------------------------------------------------------------------

static void put32(uint8_t* p, uint32_t v) {
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
    p[2] = (v >> 16) & 0xFF;
    p[3] = (v >> 24) & 0xFF;
}

static void put16(uint8_t* p, uint16_t v) {
    p[0] = v & 0xFF;
    p[1] = (v >> 8) & 0xFF;
}

void writeWavHeader(uint8_t* out, uint32_t sampleRate, uint32_t dataBytes) {
    memcpy(out, "RIFF", 4);
    put32(out + 4, 36 + dataBytes);
    memcpy(out + 8, "WAVEfmt ", 8);
    put32(out + 16, 16);              // размер блока fmt
    put16(out + 20, 1);               // PCM
    put16(out + 22, 1);               // моно
    put32(out + 24, sampleRate);
    put32(out + 28, sampleRate * 2);  // байт в секунду
    put16(out + 32, 2);               // байт на отсчёт
    put16(out + 34, 16);              // бит на отсчёт
    memcpy(out + 36, "data", 4);
    put32(out + 40, dataBytes);
}

// --- Станции -------------------------------------------------------------------------------

static void copyTrimmed(char* dst, size_t size, const char* from, const char* to) {
    while (from < to && (*from == ' ' || *from == '\t' || *from == '\n' || *from == '\r')) ++from;
    while (to > from && (to[-1] == ' ' || to[-1] == '\t' || to[-1] == '\n' || to[-1] == '\r')) --to;
    size_t len = (size_t)(to - from);
    if (len >= size) {
        len = size - 1;
    }
    memcpy(dst, from, len);
    dst[len] = '\0';
}

int parseStations(const char* text, Station* out, int maxCount) {
    if (text == nullptr) {
        return 0;
    }
    int count = 0;
    const char* p = text;
    while (*p != '\0' && count < maxCount) {
        const char* end = strchr(p, ';');
        if (end == nullptr) {
            end = p + strlen(p);
        }
        const char* bar = static_cast<const char*>(memchr(p, '|', (size_t)(end - p)));
        if (bar != nullptr) {
            Station& s = out[count];
            copyTrimmed(s.name, sizeof(s.name), p, bar);
            copyTrimmed(s.url, sizeof(s.url), bar + 1, end);
            const bool urlOk = strncmp(s.url, "http://", 7) == 0 || strncmp(s.url, "https://", 8) == 0;
            if (s.name[0] != '\0' && urlOk) {
                ++count;
            }
        }
        p = (*end == ';') ? end + 1 : end;
    }
    return count;
}

}  // namespace audio_dsp
