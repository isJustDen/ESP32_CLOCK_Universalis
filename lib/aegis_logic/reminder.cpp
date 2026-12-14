// reminder.cpp — описание модуля в reminder.h

#include "reminder.h"

#include <string.h>

#include "alarm_clock.h"
#include "telegram_data.h"

namespace reminder {

int64_t atMinute(int minuteOfDay, int64_t now, int32_t secOfDay) {
    int64_t delta = static_cast<int64_t>(minuteOfDay) * 60 - secOfDay;
    if (delta <= 0) delta += 86400;  // уже прошло сегодня — завтра
    return now + delta;
}

int64_t parse(const char* arg, int64_t now, int32_t secOfDay, const char** text) {
    if (text) *text = "";
    if (arg == nullptr) return 0;
    while (*arg == ' ') ++arg;
    // Первое слово — время.
    char word[16];
    size_t n = 0;
    while (arg[n] != '\0' && arg[n] != ' ' && n + 1 < sizeof(word)) {
        word[n] = arg[n];
        ++n;
    }
    word[n] = '\0';
    if (n == 0) return 0;
    const char* rest = arg + n;
    while (*rest == ' ') ++rest;
    if (text) *text = rest;

    if (strchr(word, ':') != nullptr) {
        const alarm_clock::Rule r = alarm_clock::parse(word, "");
        return r.enabled ? atMinute(r.minute, now, secOfDay) : 0;
    }
    const int32_t sec = telegram_data::parseDuration(word);
    return sec > 0 ? now + sec : 0;
}

}  // namespace reminder
