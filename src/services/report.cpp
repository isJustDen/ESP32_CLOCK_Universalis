// report.cpp — описание модуля в report.h

#include "report.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "net_data.h"

namespace report {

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
    add(out, size, "%s Воздух: %s. %s\n", levelEmoji(s.airResult.overall),
        air_quality::levelName(s.airResult.overall), s.airResult.advice);
    add(out, size, "CO₂ %s ppm, PM2.5 %s мкг/м³\n", val(a, 16, "%.0f", s.air.co2Ppm),
        val(b, 16, "%.1f", s.air.pm25));
    add(out, size, "%s °C, влажность %s %%\n", val(c, 16, "%.1f", s.air.temperatureC),
        val(d, 16, "%.0f", s.air.humidityPct));
    add(out, size, "VOC %s, NOx %s\n", val(e, 16, "%.0f", s.air.vocIndex),
        val(f, 16, "%.0f", s.air.noxIndex));
}

void radiation(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    char a[16], b[16], c[16];
    add(out, size, "%s Радиация: %s мкР/ч\n", s.radAlarm ? "☢️ ТРЕВОГА." : "☢️",
        val(a, 16, "%.1f", s.radDynamic));
    add(out, size, "Свой фон %s, порог тревоги %s мкР/ч\n", val(b, 16, "%.1f", s.radBaseline),
        val(c, 16, "%.1f", s.radThreshold));
    if (isnan(s.radBaseline)) {
        add(out, size, "(свой фон набирается первый час после включения)\n");
    }
}

void weather(const state::Snapshot& s, char* out, size_t size) {
    out[0] = '\0';
    const net_data::Weather& w = s.weather;
    if (!w.valid) {
        add(out, size, "🌤 Погода: нет данных\n");
        return;
    }
    char wind[16];
    add(out, size, "🌤 %s: %+.0f °C, %s\n", w.city, w.tempC, w.description);
    add(out, size, "Ощущается %+.0f °C, ветер %s м/с %s\n", w.feelsLikeC,
        val(wind, 16, "%.1f", w.windMs), net_data::windDirection(w.windDeg));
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
            add(out, size, "Страх/жадность %d (%s)\n", c.fearGreed,
                net_data::fearGreedRu(c.fearGreedText));
        }
    } else {
        add(out, size, "💰 Крипта: нет данных\n");
    }
    const net_data::Currency& fx = s.currency;
    if (fx.valid) {
        add(out, size, "💱 USD %.2f, EUR %.2f, RUB %.2f ₸\n", fx.usdKzt, fx.eurKzt, fx.rubKzt);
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
    if (!s.usbPower) {
        add(out, size, "\n🔋 Работаю от аккумулятора\n");
    }
}

}  // namespace report
