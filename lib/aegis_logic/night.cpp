// night.cpp — описание модуля в night.h

#include "night.h"

namespace night {

// «7» или «07:30» -> минута суток. false — не время.
static bool parseTime(const char*& p, uint16_t& out) {
    int h = 0, m = 0, digits = 0;
    while (*p == ' ') ++p;
    while (*p >= '0' && *p <= '9' && digits < 2) {
        h = h * 10 + (*p++ - '0');
        ++digits;
    }
    if (digits == 0 || h > 23) return false;
    if (*p == ':') {
        ++p;
        digits = 0;
        while (*p >= '0' && *p <= '9' && digits < 2) {
            m = m * 10 + (*p++ - '0');
            ++digits;
        }
        if (digits != 2 || m > 59) return false;
    }
    while (*p == ' ') ++p;
    out = static_cast<uint16_t>(h * 60 + m);
    return true;
}

Window parse(const char* text) {
    Window w;
    if (text == nullptr) return w;
    const char* p = text;
    uint16_t a = 0, b = 0;
    if (!parseTime(p, a) || *p != '-') return w;
    ++p;
    if (!parseTime(p, b) || *p != '\0' || a == b) return w;
    w.startMin = a;
    w.endMin = b;
    w.enabled = true;
    return w;
}

bool isNight(const Window& w, uint16_t minuteOfDay) {
    if (!w.enabled) return false;
    if (w.startMin < w.endMin) {  // например 1-6: внутри одних суток
        return minuteOfDay >= w.startMin && minuteOfDay < w.endMin;
    }
    // через полночь: 23-7
    return minuteOfDay >= w.startMin || minuteOfDay < w.endMin;
}

}  // namespace night
