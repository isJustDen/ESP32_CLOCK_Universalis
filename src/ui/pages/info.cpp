// =============================================================================
//  Погода и Рынки
// =============================================================================
//  Погода: большая температура и описание слева, карточка подробностей
//  справа, восход и закат внизу.
//  Рынки: пять монет карточками-строками (цена и изменение за сутки
//  зелёным или красным), индексы страха/жадности и альтсезона, курсы тенге.
//  Под обеими — когда обновлялось или почему нет данных.
// =============================================================================

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

#include "core/i18n.h"
#include "core/state.h"
#include "net_data.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

// «Обновлено 3 мин назад» или почему данных нет.
static void setFooter(lv_obj_t* label, uint32_t atMs, const state::Snapshot& s) {
    if (atMs != 0) {
        const uint32_t min = (millis() - atMs) / 60000;
        // Старше часа — предупреждающим цветом: цифры на экране уже не «сейчас».
        lv_obj_set_style_text_color(label, min >= 60 ? theme::warn() : theme::muted(), 0);
        if (min == 0) {
            lv_label_set_text(label, t("Обновлено только что", "Updated just now"));
        } else if (min >= 60) {
            lv_label_set_text_fmt(label, t("Данные устарели: %lu ч %lu мин назад", "Old data: %lu h %lu min ago"),
                                  (unsigned long)(min / 60), (unsigned long)(min % 60));
        } else {
            lv_label_set_text_fmt(label, t("Обновлено %lu мин назад", "Updated %lu min ago"),
                                  (unsigned long)min);
        }
    } else if (!s.wifiConfigured) {
        lv_label_set_text(label, t("Wi‑Fi не настроен: Настройки → Wi‑Fi", "Wi‑Fi not set: Settings → Wi‑Fi"));
    } else if (!s.wifiConnected) {
        lv_label_set_text(label, t("Нет Wi‑Fi, жду подключения...", "No Wi‑Fi, waiting..."));
    } else if (s.netError[0] != '\0') {
        lv_label_set_text(label, s.netError);
    } else {
        lv_label_set_text(label, t("Загружаю...", "Loading..."));
    }
}

static void fmtOrDash(char* buf, size_t size, const char* fmt, float v) {
    if (isnan(v)) snprintf(buf, size, "—");
    else snprintf(buf, size, fmt, v);
}

// Время восхода/заката в поясе города.
static void cityTime(char* buf, size_t size, int64_t unixTime, int32_t offset) {
    if (unixTime == 0) {
        snprintf(buf, size, "—");
        return;
    }
    const time_t tt = static_cast<time_t>(unixTime + offset);
    struct tm tmv;
    gmtime_r(&tt, &tmv);
    snprintf(buf, size, "%02d:%02d", tmv.tm_hour, tmv.tm_min);
}

// --- Погода -------------------------------------------------------------------------
static struct {
    lv_obj_t* city;
    lv_obj_t* temp;
    lv_obj_t* desc;
    lv_obj_t* details;
    lv_obj_t* sun;
    lv_obj_t* footer;
} W;

static void refreshWeather() {
    const state::Snapshot s = state::get();
    const net_data::Weather& w = s.weather;
    setFooter(W.footer, s.weatherAtMs, s);
    if (!w.valid) return;
    lv_label_set_text(W.city, w.city);
    lv_label_set_text_fmt(W.temp, "%+.0f°", w.tempC);
    lv_label_set_text(W.desc, w.description);

    char feels[16], hum[16], pres[16], wind[16];
    fmtOrDash(feels, sizeof(feels), "%+.0f°", w.feelsLikeC);
    fmtOrDash(hum, sizeof(hum), "%.0f %%", w.humidityPct);
    fmtOrDash(pres, sizeof(pres), "%.0f", i18n::en() ? w.pressureHpa : net_data::hpaToMmHg(w.pressureHpa));
    fmtOrDash(wind, sizeof(wind), "%.1f", w.windMs);
    lv_label_set_text_fmt(W.details,
                          t("Ощущается  %s\nВлажность  %s\nДавление  %s мм\nВетер  %s м/с %s\nОблачность  %d %%",
                            "Feels like  %s\nHumidity  %s\nPressure  %s hPa\nWind  %s m/s %s\nClouds  %d %%"),
                          feels, hum, pres, wind, i18n::en() ? "" : net_data::windDirection(w.windDeg),
                          w.cloudsPct < 0 ? 0 : w.cloudsPct);
    char rise[8], set[8];
    cityTime(rise, sizeof(rise), w.sunrise, w.tzOffsetSec);
    cityTime(set, sizeof(set), w.sunset, w.tzOffsetSec);
    // Воздух на улице (OpenWeatherMap, индекс 1..5) — в ту же строку.
    static const char* const AQI_RU[] = {"", "хороший", "неплохой", "средний", "плохой", "очень плохой"};
    static const char* const AQI_EN[] = {"", "good", "fair", "moderate", "poor", "very poor"};
    const net_data::OutdoorAir& a = s.outdoor;
    if (a.valid) {
        lv_label_set_text_fmt(W.sun, t("Восход %s   Закат %s   Воздух: %s", "Sunrise %s   Sunset %s   Air: %s"), rise,
                              set, i18n::en() ? AQI_EN[a.aqi] : AQI_RU[a.aqi]);
    } else {
        lv_label_set_text_fmt(W.sun, t("Восход %s     Закат %s", "Sunrise %s     Sunset %s"), rise, set);
    }
}

void buildWeather(lv_obj_t* tile) {
    W.city = theme::label(tile, fonts::normal(), theme::muted(), t("Погода", "Weather"));
    lv_obj_align(W.city, LV_ALIGN_TOP_LEFT, 16, 4);
    W.temp = theme::label(tile, fonts::huge(), theme::text(), "—");
    lv_obj_align(W.temp, LV_ALIGN_TOP_LEFT, 12, 40);
    W.desc = theme::label(tile, fonts::normal(), theme::accent(), "");
    lv_obj_set_width(W.desc, 220);
    lv_label_set_long_mode(W.desc, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(W.desc, LV_ALIGN_TOP_LEFT, 16, 130);

    lv_obj_t* card = theme::cardBox(tile, 220, 176);
    lv_obj_align(card, LV_ALIGN_TOP_RIGHT, -12, 6);
    W.details = theme::label(card, fonts::small(), theme::text(), "");
    lv_obj_set_style_text_line_space(W.details, 8, 0);

    W.sun = theme::label(tile, fonts::small(), theme::text(), "");
    lv_obj_align(W.sun, LV_ALIGN_BOTTOM_LEFT, 16, -36);
    W.footer = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_align(W.footer, LV_ALIGN_BOTTOM_LEFT, 16, -10);

    app::onRefresh(tile, refreshWeather);
}

// --- Рынки --------------------------------------------------------------------------
static struct {
    lv_obj_t* price[net_data::COIN_COUNT];
    lv_obj_t* change[net_data::COIN_COUNT];
    lv_obj_t* index;
    lv_obj_t* fx;
    lv_obj_t* footer;
} M;

static void fmtPrice(char* buf, size_t size, float p) {
    if (isnan(p)) snprintf(buf, size, "—");
    else if (p >= 1000) snprintf(buf, size, "$%.0f", p);
    else if (p >= 10) snprintf(buf, size, "$%.2f", p);
    else snprintf(buf, size, "$%.4f", p);
}

static void refreshMarkets() {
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
            lv_obj_set_style_text_color(M.change[i], ch > 0 ? theme::good() : ch < 0 ? theme::bad() : theme::text(), 0);
        }
    }
    char fg[48] = "—", alt[24] = "—";
    if (c.fearGreed >= 0) {
        snprintf(fg, sizeof(fg), "%d, %s", c.fearGreed,
                 i18n::en() ? c.fearGreedText : net_data::fearGreedRu(c.fearGreedText));
    }
    if (c.altcoinIndex >= 0) snprintf(alt, sizeof(alt), "%d", c.altcoinIndex);
    lv_label_set_text_fmt(M.index, t("Страх/жадность\n%s\n\nАльтсезон\n%s", "Fear/greed\n%s\n\nAltseason\n%s"), fg, alt);

    const net_data::Currency& fx = s.currency;
    if (fx.valid) {
        char usd[16], eur[16], rub[16], cny[16];
        fmtOrDash(usd, sizeof(usd), "%.2f", fx.usdKzt);
        fmtOrDash(eur, sizeof(eur), "%.2f", fx.eurKzt);
        fmtOrDash(rub, sizeof(rub), "%.2f", fx.rubKzt);
        fmtOrDash(cny, sizeof(cny), "%.2f", fx.cnyKzt);
        lv_label_set_text_fmt(M.fx, "USD %s   EUR %s   RUB %s   CNY %s ₸", usd, eur, rub, cny);
    } else {
        lv_label_set_text(M.fx, t("Курсы: —", "Rates: —"));
    }
}

void buildMarkets(lv_obj_t* tile) {
    lv_obj_t* list = theme::cardBox(tile, 290, 196);
    lv_obj_align(list, LV_ALIGN_TOP_LEFT, 12, 4);
    for (int i = 0; i < net_data::COIN_COUNT; ++i) {
        const int y = i * 36;
        lv_obj_t* sym = theme::label(list, fonts::small(), theme::muted(), net_data::Crypto{}.coins[i].symbol);
        lv_obj_set_pos(sym, 0, y + 4);
        M.price[i] = theme::label(list, fonts::normal(), theme::text(), "—");
        lv_obj_set_pos(M.price[i], 64, y);
        M.change[i] = theme::label(list, fonts::small(), theme::text(), "");
        lv_obj_align(M.change[i], LV_ALIGN_TOP_RIGHT, 0, y + 4);
    }
    lv_obj_t* idx = theme::cardBox(tile, 154, 196);
    lv_obj_align(idx, LV_ALIGN_TOP_RIGHT, -12, 4);
    M.index = theme::label(idx, fonts::small(), theme::text(), "");
    M.fx = theme::label(tile, fonts::small(), theme::text(), "");
    lv_obj_align(M.fx, LV_ALIGN_BOTTOM_LEFT, 16, -36);
    M.footer = theme::label(tile, fonts::small(), theme::muted(), "");
    lv_obj_align(M.footer, LV_ALIGN_BOTTOM_LEFT, 16, -10);
    app::onRefresh(tile, refreshMarkets);
}

}  // namespace pages
