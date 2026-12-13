// info_screens.cpp — описание модуля в info_screens.h

#include "info_screens.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

#include "core/state.h"
#include "net_data.h"
#include "ui/fonts.h"

namespace info_screens {

// ============================== общие помощники ==============================

static lv_obj_t* makeLabel(lv_obj_t* parent, const lv_font_t* font, int x, int y,
                           const char* text = "") {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_label_set_text(l, text);
    lv_obj_set_pos(l, x, y);
    return l;
}

static lv_color_t grey() { return lv_palette_lighten(LV_PALETTE_GREY, 1); }

// Строка свежести данных внизу экрана.
static void setFooter(lv_obj_t* label, uint32_t atMs, const state::Snapshot& s) {
    if (atMs != 0) {
        const uint32_t min = (millis() - atMs) / 60000;
        if (min == 0) {
            lv_label_set_text(label, "Обновлено только что");
        } else {
            lv_label_set_text_fmt(label, "Обновлено %lu мин назад", (unsigned long)min);
        }
    } else if (!s.wifiConfigured) {
        lv_label_set_text(label, "Wi-Fi не настроен: в мониторе порта набери help");
    } else if (!s.wifiConnected) {
        lv_label_set_text(label, "Нет Wi-Fi, жду подключения...");
    } else if (s.netError[0] != '\0') {
        lv_label_set_text(label, s.netError);
    } else {
        lv_label_set_text(label, "Загружаю...");
    }
}

static void fmtOrDash(char* buf, size_t size, const char* fmt, float v) {
    if (isnan(v)) {
        snprintf(buf, size, "—");
    } else {
        snprintf(buf, size, fmt, v);
    }
}

// Время «чч:мм» по поясу города (unix + сдвиг, без учёта пояса устройства).
static void cityTime(char* buf, size_t size, int64_t unixTime, int32_t offset) {
    if (unixTime == 0) {
        snprintf(buf, size, "—");
        return;
    }
    const time_t t = static_cast<time_t>(unixTime + offset);
    struct tm tmv;
    gmtime_r(&t, &tmv);
    snprintf(buf, size, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
}

// =================================== Погода ===================================

static struct {
    lv_obj_t* city;
    lv_obj_t* temp;
    lv_obj_t* desc;
    lv_obj_t* details;
    lv_obj_t* sun;
    lv_obj_t* footer;
} W;

static void weatherRefresh(lv_timer_t*) {
    const state::Snapshot s = state::get();
    const net_data::Weather& w = s.weather;
    setFooter(W.footer, s.weatherAtMs, s);
    if (!w.valid) {
        return;
    }

    lv_label_set_text(W.city, w.city);
    lv_label_set_text_fmt(W.temp, "%+.0f°", w.tempC);

    // Описание с большой буквы: сервер присылает «пасмурно». В UTF-8 русская
    // буква — 2 байта, поэтому просто меняем первую букву на заглавную по таблице.
    char desc[64];
    snprintf(desc, sizeof(desc), "%s", w.description);
    const unsigned char b0 = desc[0], b1 = desc[1];
    if (b0 == 0xD0 && b1 >= 0xB0 && b1 <= 0xBF) {          // а..п -> А..П
        desc[1] = static_cast<char>(b1 - 0x20);
    } else if (b0 == 0xD1 && b1 >= 0x80 && b1 <= 0x8F) {   // р..я -> Р..Я
        desc[0] = static_cast<char>(0xD0);
        desc[1] = static_cast<char>(b1 + 0x20);
    }
    lv_label_set_text(W.desc, desc);

    char feels[16], hum[16], pres[16], wind[16], gust[16];
    fmtOrDash(feels, sizeof(feels), "%+.0f°", w.feelsLikeC);
    fmtOrDash(hum, sizeof(hum), "%.0f %%", w.humidityPct);
    fmtOrDash(pres, sizeof(pres), "%.0f", net_data::hpaToMmHg(w.pressureHpa));
    fmtOrDash(wind, sizeof(wind), "%.1f", w.windMs);
    fmtOrDash(gust, sizeof(gust), "%.0f", w.windGustMs);
    lv_label_set_text_fmt(W.details,
                          "Ощущается как %s\n"
                          "Влажность %s\n"
                          "Давление %s мм рт. ст.\n"
                          "Ветер %s м/с, %s (порывы до %s)\n"
                          "Облачность %d %%",
                          feels, hum, pres, wind, net_data::windDirection(w.windDeg), gust,
                          w.cloudsPct < 0 ? 0 : w.cloudsPct);

    char rise[8], set[8];
    cityTime(rise, sizeof(rise), w.sunrise, w.tzOffsetSec);
    cityTime(set, sizeof(set), w.sunset, w.tzOffsetSec);
    const int64_t day = w.sunset - w.sunrise;
    if (w.sunrise != 0 && day > 0) {
        lv_label_set_text_fmt(W.sun, "Восход %s   Закат %s   День %d ч %02d мин", rise, set,
                              (int)(day / 3600), (int)(day % 3600 / 60));
    } else {
        lv_label_set_text_fmt(W.sun, "Восход %s   Закат %s", rise, set);
    }
}

void buildWeather(lv_obj_t* parent) {
    W.city = makeLabel(parent, fonts::large(), 12, 8, "Погода");
    W.temp = makeLabel(parent, fonts::huge(), 12, 48, "—");
    W.desc = makeLabel(parent, fonts::normal(), 14, 134, "");
    W.details = makeLabel(parent, fonts::small(), 236, 56, "");
    lv_obj_set_style_text_line_space(W.details, 6, 0);
    W.sun = makeLabel(parent, fonts::small(), 12, 236, "");
    W.footer = makeLabel(parent, fonts::small(), 12, 290, "");
    lv_obj_set_style_text_color(W.footer, grey(), 0);

    weatherRefresh(nullptr);
    lv_timer_create(weatherRefresh, 1000, nullptr);
}

// =================================== Рынки ====================================

static struct {
    lv_obj_t* price[net_data::COIN_COUNT];
    lv_obj_t* change[net_data::COIN_COUNT];
    lv_obj_t* fearGreed;
    lv_obj_t* altseason;
    lv_obj_t* fx;
    lv_obj_t* footer;
} M;

// Цена: крупные без копеек, мелкие (XRP) с четырьмя знаками.
static void fmtPrice(char* buf, size_t size, float p) {
    if (isnan(p)) {
        snprintf(buf, size, "—");
    } else if (p >= 1000) {
        snprintf(buf, size, "$%.0f", p);
    } else if (p >= 10) {
        snprintf(buf, size, "$%.2f", p);
    } else {
        snprintf(buf, size, "$%.4f", p);
    }
}

// Цвет индекса страха и жадности: страх — оранжевый, жадность — зелёный.
static lv_color_t fearGreedColor(int v) {
    if (v < 0) return grey();
    if (v <= 25) return lv_palette_main(LV_PALETTE_DEEP_ORANGE);
    if (v <= 45) return lv_palette_main(LV_PALETTE_ORANGE);
    if (v <= 55) return lv_color_white();
    if (v <= 75) return lv_palette_main(LV_PALETTE_LIGHT_GREEN);
    return lv_palette_main(LV_PALETTE_GREEN);
}

static void marketsRefresh(lv_timer_t*) {
    const state::Snapshot s = state::get();
    const net_data::Crypto& c = s.crypto;
    setFooter(M.footer, s.cryptoAtMs != 0 ? s.cryptoAtMs : s.currencyAtMs, s);

    char buf[32];
    for (int i = 0; i < net_data::COIN_COUNT; ++i) {
        fmtPrice(buf, sizeof(buf), c.coins[i].priceUsd);
        lv_label_set_text(M.price[i], buf);
        const float ch = c.coins[i].change24hPct;
        if (isnan(ch)) {
            lv_label_set_text(M.change[i], "");
        } else {
            lv_label_set_text_fmt(M.change[i], "%+.1f%%", ch);
            lv_obj_set_style_text_color(
                M.change[i],
                ch > 0 ? lv_palette_main(LV_PALETTE_GREEN)
                       : (ch < 0 ? lv_palette_main(LV_PALETTE_RED) : lv_color_white()),
                0);
        }
    }

    if (c.fearGreed >= 0) {
        lv_label_set_text_fmt(M.fearGreed, "Страх/жадность: %d, %s", c.fearGreed,
                              net_data::fearGreedRu(c.fearGreedText));
    } else {
        lv_label_set_text(M.fearGreed, "Страх/жадность: —");
    }
    lv_obj_set_style_text_color(M.fearGreed, fearGreedColor(c.fearGreed), 0);

    if (c.altcoinIndex >= 0) {
        lv_label_set_text_fmt(M.altseason, "Альтсезон: %d%s", c.altcoinIndex,
                              c.altcoinIndex >= 75 ? " — сезон альткоинов"
                              : c.altcoinIndex <= 25 ? " — сезон биткоина" : "");
    } else {
        lv_label_set_text(M.altseason, "Альтсезон: —");
    }

    const net_data::Currency& fx = s.currency;
    if (fx.valid) {
        char usd[16], eur[16], rub[16], cny[16];
        fmtOrDash(usd, sizeof(usd), "%.2f", fx.usdKzt);
        fmtOrDash(eur, sizeof(eur), "%.2f", fx.eurKzt);
        fmtOrDash(rub, sizeof(rub), "%.2f", fx.rubKzt);
        fmtOrDash(cny, sizeof(cny), "%.2f", fx.cnyKzt);
        lv_label_set_text_fmt(M.fx, "USD %s   EUR %s   RUB %s   CNY %s  ₸", usd, eur, rub, cny);
    } else {
        lv_label_set_text(M.fx, "Курсы: —");
    }
}

void buildMarkets(lv_obj_t* parent) {
    makeLabel(parent, fonts::large(), 12, 8, "Рынки");

    // Таблица монет: символ, цена, изменение за сутки.
    for (int i = 0; i < net_data::COIN_COUNT; ++i) {
        const int y = 52 + i * 34;
        lv_obj_t* sym = makeLabel(parent, fonts::normal(), 12, y,
                                  net_data::Crypto{}.coins[i].symbol);
        lv_obj_set_style_text_color(sym, grey(), 0);
        M.price[i] = makeLabel(parent, fonts::normal(), 90, y, "—");
        M.change[i] = makeLabel(parent, fonts::normal(), 250, y, "");
    }
    M.fearGreed = makeLabel(parent, fonts::small(), 12, 220, "");
    M.altseason = makeLabel(parent, fonts::small(), 12, 244, "");
    M.fx = makeLabel(parent, fonts::small(), 12, 268, "");
    M.footer = makeLabel(parent, fonts::small(), 12, 294, "");
    lv_obj_set_style_text_color(M.footer, grey(), 0);

    marketsRefresh(nullptr);
    lv_timer_create(marketsRefresh, 1000, nullptr);
}

}  // namespace info_screens
