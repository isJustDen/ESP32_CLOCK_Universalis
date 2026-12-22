// report.cpp — описание модуля в report.h

#include "report.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "core/i18n.h"
#include "history.h"
#include "net_data.h"
#include "services/history_log.h"
#include "services/reminders.h"

namespace report {

using i18n::t;

// Дописать строку в конец буфера (как printf), не выходя за размер.
static void add(char* out, size_t size, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void add(char* out, size_t size, const char* fmt, ...) {
    const size_t used = strlen(out);
    if (used + 1 >= size) {
        return;
    }
    va_list args;
    va_start(args, fmt);
    vsnprintf(out + used, size - used, fmt, args);
    va_end(args);
}

// Значение или «—», если NAN.
static const char* val(char* buf, size_t size, const char* fmt, float v) {
    if (isnan(v)) {
        snprintf(buf, size, "—");
    } else {
        snprintf(buf, size, fmt, v);
    }
    return buf;
}

static const char* levelEmoji(air_quality::Level l) {
    switch (l) {
        case air_quality::Level::Good:     return "🟢";
        case air_quality::Level::Moderate: return "🟡";
        case air_quality::Level::Bad:      return "🔴";
        default:                           return "⚪";
    }
}

void air(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    char a[16], b[16], c[16], d[16], e[16], f[16];
    const bool en = i18n::en();
    add(out, size, t("%s Воздух: %s. %s\n", "%s Air: %s. %s\n"), levelEmoji(s.airResult.overall),
        en ? air_quality::levelNameEn(s.airResult.overall) : air_quality::levelName(s.airResult.overall),
        en ? air_quality::adviceEn(s.airResult) : s.airResult.advice);
    add(out, size, t("CO₂ %s ppm, PM2.5 %s мкг/м³\n", "CO₂ %s ppm, PM2.5 %s µg/m³\n"),
        val(a, 16, "%.0f", s.air.co2Ppm), val(b, 16, "%.1f", s.air.pm25));
    add(out, size, t("%s °C, влажность %s %%\n", "%s °C, humidity %s %%\n"),
        val(c, 16, "%.1f", s.air.temperatureC), val(d, 16, "%.0f", s.air.humidityPct));
    add(out, size, "VOC %s, NOx %s\n", val(e, 16, "%.0f", s.air.vocIndex),
        val(f, 16, "%.0f", s.air.noxIndex));
}

void radiation(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    char a[16], b[16], c[16];
    add(out, size, t("%s Радиация: %s мкР/ч\n", "%s Radiation: %s µR/h\n"),
        s.radAlarm ? t("☢️ ТРЕВОГА.", "☢️ ALARM.") : "☢️", val(a, 16, "%.1f", s.radDynamic));
    add(out, size, t("Свой фон %s, порог тревоги %s мкР/ч\n", "Background %s, alarm threshold %s µR/h\n"),
        val(b, 16, "%.1f", s.radBaseline), val(c, 16, "%.1f", s.radThreshold));
    if (!s.radTubeOk) {
        add(out, size, "%s", s.hasRadsens
                                 ? t("⚠️ Трубка 15 минут не даёт импульсов: счётчик неисправен\n",
                                     "⚠️ No tube pulses for 15 minutes: the counter is faulty\n")
                                 : t("⚠️ RadSens не отвечает: радиация не контролируется\n",
                                     "⚠️ RadSens does not answer: radiation is not monitored\n"));
    }
    if (isnan(s.radBaseline)) {
        add(out, size, "%s", t("(свой фон набирается первый час после включения)\n",
                               "(background is learned during the first hour after power-on)\n"));
    }
}

void weather(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    const net_data::Weather& w = s.weather;
    if (!w.valid) {
        add(out, size, "%s", t("🌤 Погода: нет данных\n", "🌤 Weather: no data\n"));
        return;
    }
    char wind[16];
    add(out, size, "🌤 %s: %+.0f °C, %s\n", w.city, w.tempC, w.description);
    add(out, size, t("Ощущается %+.0f °C, ветер %s м/с %s\n", "Feels like %+.0f °C, wind %s m/s %s\n"),
        w.feelsLikeC, val(wind, 16, "%.1f", w.windMs),
        i18n::en() ? "" : net_data::windDirection(w.windDeg));
    const net_data::ForecastDay& tomorrow = s.forecast.days[0];
    if (s.forecast.valid && !isnan(tomorrow.minC)) {
        add(out, size, t("Завтра %+.0f…%+.0f °C, осадки %d%%\n", "Tomorrow %+.0f…%+.0f °C, precipitation %d%%\n"),
            tomorrow.minC, tomorrow.maxC, tomorrow.popPct < 0 ? 0 : tomorrow.popPct);
    }
}

void markets(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    const net_data::Crypto& c = s.crypto;
    if (c.valid) {
        add(out, size, "💰 ");
        for (const net_data::Coin& coin : c.coins) {
            if (!isnan(coin.priceUsd)) {
                add(out, size, "%s $%.*f (%+.1f%%)  ", coin.symbol, coin.priceUsd < 10 ? 3 : 0,
                    coin.priceUsd, isnan(coin.change24hPct) ? 0.0f : coin.change24hPct);
            }
        }
        add(out, size, "\n");
        if (c.fearGreed >= 0) {
            add(out, size, t("Страх/жадность %d (%s)\n", "Fear/greed %d (%s)\n"), c.fearGreed,
                i18n::en() ? c.fearGreedText : net_data::fearGreedRu(c.fearGreedText));
        }
    } else {
        add(out, size, "%s", t("💰 Крипта: нет данных\n", "💰 Crypto: no data\n"));
    }
    const net_data::Currency& fx = s.currency;
    if (fx.valid) {
        add(out, size, "💱 USD %.2f, EUR %.2f, RUB %.2f ₸\n", fx.usdKzt, fx.eurKzt, fx.rubKzt);
    }
}

void stats(uint32_t hours, char* out, size_t size) {
    out[0] = '\0';
    history::DayRecord r;
    if (!history_log::summary(hours, r)) {
        add(out, size, "%s", t("📊 Истории пока нет: точка пишется раз в 5 минут, нужно точное время\n",
                               "📊 No history yet: a point is saved every 5 minutes once the time is set\n"));
        return;
    }
    add(out, size, t("📊 За %lu ч: мин / сред / макс\n", "📊 Last %lu h: min / avg / max\n"), (unsigned long)hours);
    static const char* const RU[] = {"CO₂, ppm", "PM2.5, мкг/м³", "Темп., °C", "Влажн., %", "VOC", "Радиация, мкР/ч"};
    static const char* const EN[] = {"CO₂, ppm", "PM2.5, µg/m³", "Temp, °C", "Humidity, %", "VOC", "Radiation, µR/h"};
    for (int m = 0; m < history::METRIC_COUNT; ++m) {
        if (r.avg[m] == history::NONE) continue;
        const history::Metric mm = history::Metric(m);
        const int dec = history::scale(mm) > 1 ? 1 : 0;
        add(out, size, "%s: %.*f / %.*f / %.*f\n", i18n::en() ? EN[m] : RU[m], dec, history::decode(r.min[m], mm),
            dec, history::decode(r.avg[m], mm), dec, history::decode(r.max[m], mm));
    }
}

// Среднее отрезка [from, to) массива суточных средних, NAN — пусто.
static float meanOf(const float* v, int from, int to) {
    float sum = 0.0f;
    int n = 0;
    for (int i = from; i < to; ++i) {
        if (!isnan(v[i])) {
            sum += v[i];
            ++n;
        }
    }
    return n > 0 ? sum / n : NAN;
}

void weekly(char* out, size_t size) {
    out[0] = '\0';
    struct Row {
        history::Metric metric;
        const char* ru;
        const char* en;
        int decimals;
    };
    static const Row ROWS[] = {
        {history::Co2, "CO₂, ppm", "CO₂, ppm", 0},
        {history::Pm25, "PM2.5, мкг/м³", "PM2.5, µg/m³", 1},
        {history::Temp, "Темп., °C", "Temp, °C", 1},
        {history::Humidity, "Влажн., %", "Humidity, %", 0},
    };
    bool header = false;
    for (const Row& r : ROWS) {
        // 14 последних суток: [0..7) — прошлая неделя, [7..14) — эта.
        float days[14];
        float lo, hi;
        if (history_log::daySeries(r.metric, 14, days, 14, lo, hi) == 0) continue;
        const float prev = meanOf(days, 0, 7);
        const float cur = meanOf(days, 7, 14);
        if (isnan(cur)) continue;
        if (!header) {
            add(out, size, "%s", t("📅 Неделя (среднее; в скобках — прошлая неделя)\n",
                                   "📅 The week (average; last week in brackets)\n"));
            header = true;
        }
        if (isnan(prev)) {
            add(out, size, "%s: %.*f\n", t(r.ru, r.en), r.decimals, cur);
        } else {
            add(out, size, "%s: %.*f (%.*f)\n", t(r.ru, r.en), r.decimals, cur, r.decimals, prev);
        }
    }
}

void remindersToday(char* out, size_t size) {
    out[0] = '\0';
    const time_t now = time(nullptr);
    struct tm lt;
    localtime_r(&now, &lt);
    reminders::Item items[reminders::MAX];
    const int n = reminders::list(items, reminders::MAX);
    for (int i = 0; i < n; ++i) {
        const time_t w = items[i].when;
        struct tm wt;
        localtime_r(&w, &wt);
        if (wt.tm_yday != lt.tm_yday || wt.tm_year != lt.tm_year) continue;
        if (out[0] == '\0') add(out, size, "%s", t("🔔 Сегодня:\n", "🔔 Today:\n"));
        add(out, size, "%02d:%02d — %s\n", wt.tm_hour, wt.tm_min, items[i].text);
    }
}

void full(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    const time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    add(out, size, "AegisDesk, %02d:%02d %02d.%02d\n\n", t.tm_hour, t.tm_min, t.tm_mday,
        t.tm_mon + 1);

    char part[400];
    air(s, part, sizeof(part));
    add(out, size, "%s\n", part);
    radiation(s, part, sizeof(part));
    add(out, size, "%s\n", part);
    weather(s, part, sizeof(part));
    add(out, size, "%s\n", part);
    markets(s, part, sizeof(part));
    add(out, size, "%s", part);
    // Сводка по истории за сутки: как было ночью и днём, а не только сейчас.
    history::DayRecord r;
    if (history_log::summary(24, r) && r.avg[history::Co2] != history::NONE) {
        add(out, size, i18n::t("\n📊 За сутки CO₂ в среднем %.0f, максимум %.0f ppm\n",
                         "\n📊 Last 24 h CO₂ average %.0f, peak %.0f ppm\n"),
            history::decode(r.avg[history::Co2], history::Co2), history::decode(r.max[history::Co2], history::Co2));
    }
    remindersToday(part, sizeof(part));
    if (part[0] != '\0') add(out, size, "\n%s", part);
    if (!s.usbPower) {
        add(out, size, "%s", i18n::t("\n🔋 Работаю от аккумулятора\n", "\n🔋 Running on battery\n"));
    }
}

}  // namespace report
