// history.cpp — описание модуля в history.h

#include "history.h"

#include <math.h>

namespace history {

int scale(Metric m) {
    switch (m) {
        case Co2: return 1;        // ppm
        case Pm25: return 10;      // мкг/м3, 0,1
        case Temp: return 10;      // °C, 0,1
        case Humidity: return 10;  // %, 0,1
        case Voc: return 1;        // индекс 1..500
        case Rad: return 10;       // мкР/ч, 0,1
        default: return 1;
    }
}

const char* metricKey(Metric m) {
    static const char* const keys[METRIC_COUNT] = {"co2", "pm25", "temp", "rh", "voc", "rad"};
    return m < METRIC_COUNT ? keys[m] : "";
}

int16_t encode(float v, Metric m) {
    if (isnan(v)) return NONE;
    const float s = roundf(v * scale(m));
    if (s <= NONE || s > INT16_MAX) return NONE;
    return static_cast<int16_t>(s);
}

float decode(int16_t v, Metric m) {
    return v == NONE ? NAN : static_cast<float>(v) / scale(m);
}

bool Averager::add(uint32_t now, const float values[METRIC_COUNT]) {
    const uint32_t slot = now - now % STEP_S;
    bool closed = false;
    if (slot != slot_) {
        // Закрыть прошлую 5-минутку (если в ней что-то было).
        if (slot_ != 0) {
            bool any = false;
            ready_.time = slot_;
            for (int i = 0; i < METRIC_COUNT; ++i) {
                ready_.value[i] = n_[i] > 0 ? encode(static_cast<float>(sum_[i] / n_[i]), Metric(i))
                                            : NONE;
                any = any || n_[i] > 0;
            }
            hasReady_ = any;
            closed = any;
        }
        slot_ = slot;
        for (int i = 0; i < METRIC_COUNT; ++i) {
            sum_[i] = 0;
            n_[i] = 0;
        }
    }
    for (int i = 0; i < METRIC_COUNT; ++i) {
        if (!isnan(values[i])) {
            sum_[i] += values[i];
            ++n_[i];
        }
    }
    return closed;
}

bool Averager::take(Point& out) {
    if (!hasReady_) return false;
    out = ready_;
    hasReady_ = false;
    return true;
}

void Ring::push(const Point& p) {
    if (count_ > 0 && p.time <= at(count_ - 1).time) {
        const uint32_t back = at(count_ - 1).time - p.time;
        if (back < 24 * 3600) {
            return;  // часы чуть подвели назад: точку пропускаем, история цела
        }
        // Часы были сильно впереди (например, до первой синхронизации):
        // старые точки «из будущего» испортят график — начинаем заново.
        clear();
    }
    buf_[head_] = p;
    head_ = (head_ + 1) % cap_;
    if (count_ < cap_) ++count_;
}

bool daySummary(const Ring& ring, uint32_t fromUnix, uint32_t toUnix, uint32_t date, DayRecord& out) {
    int32_t sum[METRIC_COUNT] = {};
    uint16_t n[METRIC_COUNT] = {};
    out.date = date;
    for (int m = 0; m < METRIC_COUNT; ++m) {
        out.min[m] = out.avg[m] = out.max[m] = NONE;
    }
    bool any = false;
    for (size_t i = 0; i < ring.size(); ++i) {
        const Point& p = ring.at(i);
        if (p.time < fromUnix || p.time >= toUnix) continue;
        for (int m = 0; m < METRIC_COUNT; ++m) {
            const int16_t v = p.value[m];
            if (v == NONE) continue;
            if (n[m] == 0 || v < out.min[m]) out.min[m] = v;
            if (n[m] == 0 || v > out.max[m]) out.max[m] = v;
            sum[m] += v;
            ++n[m];
            any = true;
        }
    }
    for (int m = 0; m < METRIC_COUNT; ++m) {
        if (n[m] > 0) {
            // Округление к ближайшему и для отрицательных (мороз).
            out.avg[m] = static_cast<int16_t>(sum[m] >= 0 ? (sum[m] + n[m] / 2) / n[m] : -((-sum[m] + n[m] / 2) / n[m]));
        }
    }
    return any;
}

size_t pointsInFile(const FileHeader& h, size_t fileSize, size_t capacity) {
    if (h.magic != FILE_MAGIC || h.count > capacity) return 0;
    if (fileSize != sizeof(FileHeader) + h.count * sizeof(Point)) return 0;
    return h.count;
}

}  // namespace history
