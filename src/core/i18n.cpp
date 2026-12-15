// i18n.cpp — описание модуля в i18n.h

#include "i18n.h"

#include "core/settings.h"

namespace i18n {

static volatile Lang s_lang = Lang::Ru;
static volatile uint32_t s_seenVersion = UINT32_MAX;

void refresh() {
    s_seenVersion = settings::version();
    s_lang = settings::get().lang == "en" ? Lang::En : Lang::Ru;
}

// Язык перечитывается сам, когда настройки поменялись: бот, тревоги, экран
// и веб всегда говорят на текущем языке без лишних вызовов refresh().
Lang lang() {
    if (settings::version() != s_seenVersion) refresh();
    return s_lang;
}
bool en() { return lang() == Lang::En; }

const char* weekday(int d) {
    static const char* const RU[7] = {"воскресенье", "понедельник", "вторник", "среда",
                                      "четверг",     "пятница",     "суббота"};
    static const char* const EN[7] = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                      "Thursday", "Friday", "Saturday"};
    if (d < 0 || d > 6) return "";
    return en() ? EN[d] : RU[d];
}

const char* weekdayShort(int d) {
    static const char* const RU[7] = {"Вс", "Пн", "Вт", "Ср", "Чт", "Пт", "Сб"};
    static const char* const EN[7] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};
    if (d < 0 || d > 6) return "";
    return en() ? EN[d] : RU[d];
}

const char* monthGenitive(int m) {
    static const char* const RU[12] = {"января", "февраля", "марта",    "апреля",
                                       "мая",    "июня",    "июля",     "августа",
                                       "сентября", "октября", "ноября", "декабря"};
    static const char* const EN[12] = {"January", "February", "March",     "April",
                                       "May",     "June",     "July",      "August",
                                       "September", "October", "November", "December"};
    if (m < 0 || m > 11) return "";
    return en() ? EN[m] : RU[m];
}

}  // namespace i18n
