// wake_detect.cpp — описание модуля в wake_detect.h

#include "wake_detect.h"

#include <string.h>

namespace wake_detect {

int8_t quantizeFeature(uint16_t value) {
    // Как в microWakeWord: значения признаков 0..26 (в единицах 1/25,6)
    // растягиваются на -128..127. 666 = 25,6 * 26 с округлением.
    constexpr int32_t SCALE = 256;
    constexpr int32_t DIV = 666;
    int32_t v = (static_cast<int32_t>(value) * SCALE + DIV / 2) / DIV - 128;
    if (v < -128) v = -128;
    if (v > 127) v = 127;
    return static_cast<int8_t>(v);
}

void Detector::configure(uint8_t cutoff, uint8_t window) {
    cutoff_ = cutoff;
    window_ = window < 1 ? 1 : (window > MAX_WINDOW ? MAX_WINDOW : window);
    reset();
}

void Detector::reset() {
    memset(probs_, 0, sizeof(probs_));
    last_ = 0;
    ignore_ = -SLICES_BEFORE_DETECT;
}

uint8_t Detector::average() const {
    uint32_t sum = 0;
    for (int i = 0; i < window_; ++i) sum += probs_[i];
    return static_cast<uint8_t>(sum / window_);
}

bool Detector::update(bool hasNew, uint8_t prob) {
    if (hasNew) {
        last_ = static_cast<uint8_t>((last_ + 1) % window_);
        probs_[last_] = prob;
    }
    // Пауза отсчитывается только пока слово не звучит: так одно длинное
    // «Арка-а-адий» не даст двух срабатываний.
    if (probs_[last_] < cutoff_ && ignore_ < 0) {
        ++ignore_;
    }
    if (!hasNew || ignore_ < 0) {
        return false;
    }
    uint32_t sum = 0;
    for (int i = 0; i < window_; ++i) sum += probs_[i];
    if (sum > static_cast<uint32_t>(cutoff_) * window_) {
        reset();
        return true;
    }
    return false;
}

uint32_t crc32(uint32_t crc, const uint8_t* data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

bool headerValid(const ModelHeader& h, size_t maxSize) {
    return h.magic == MODEL_MAGIC && h.size >= 1024 && h.size <= maxSize &&
           memchr(h.name, '\0', sizeof(h.name)) != nullptr && h.name[0] != '\0';
}

void modelNameFromFile(const char* fileName, char* out, size_t outSize) {
    if (outSize == 0) return;
    // Без папок: «C:\models\arkadiy.tflite» -> «arkadiy.tflite».
    const char* start = fileName != nullptr ? fileName : "";
    for (const char* p = start; *p; ++p) {
        if (*p == '/' || *p == '\\') start = p + 1;
    }
    const char* dot = strrchr(start, '.');
    size_t n = 0;
    for (const char* p = start; *p && p != dot && n + 1 < outSize; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
            out[n++] = c;
        }
    }
    out[n] = '\0';
    if (n == 0) {
        strncpy(out, "custom", outSize - 1);
        out[outSize - 1] = '\0';
    }
}

}  // namespace wake_detect
