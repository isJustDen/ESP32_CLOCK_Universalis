// net_data.cpp — описание модуля в net_data.h

#include "net_data.h"

#include <ArduinoJson.h>
#include <string.h>
#include <strings.h>

namespace net_data {

// Текст ошибки копируем в свой буфер: строки внутри JsonDocument исчезают
// вместе с ним. Буфер один на модуль — разбор идёт только в задаче сети.
static char s_error[96];

static void setError(const char** error, const char* text) {
    if (error != nullptr) {
        strncpy(s_error, text != nullptr ? text : "", sizeof(s_error) - 1);
        s_error[sizeof(s_error) - 1] = '\0';
        *error = s_error;
    }
}

// Копирует строку из JSON в массив фиксированной длины (с обрезкой).
static void copyText(char* dst, size_t dstSize, const char* src) {
    if (src == nullptr) {
        src = "";
    }
    strncpy(dst, src, dstSize - 1);
    dst[dstSize - 1] = '\0';
}

// Число из JSON или NAN, если поля нет.
static float num(JsonVariantConst v) {
    return v.is<float>() ? v.as<float>() : NAN;
}

const char* coinIdList() {
    return "1,1027,5426,52,1975";
}

// Пример ответа (сокращён):
// {"weather":[{"description":"пасмурно","icon":"04n"}],
//  "main":{"temp":13.21,"feels_like":12.15,"pressure":1015,"humidity":60},
//  "wind":{"speed":5.42,"deg":241,"gust":13.23},"clouds":{"all":100},
//  "sys":{"sunrise":1779491054,"sunset":1779550573},
//  "timezone":18000,"name":"Петропавловск","cod":200}
bool parseWeather(const char* json, size_t len, Weather& out, const char** error) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "погода: ответ не JSON");
        return false;
    }
    JsonObjectConst main = doc["main"];
    if (main.isNull() || !main["temp"].is<float>()) {
        // При ошибке сервер отвечает {"cod":"404","message":"city not found"}.
        setError(error, doc["message"] | "погода: нет поля main.temp");
        return false;
    }

    Weather w;
    copyText(w.city, sizeof(w.city), doc["name"] | "");
    JsonObjectConst weather0 = doc["weather"][0];
    copyText(w.description, sizeof(w.description), weather0["description"] | "");
    copyText(w.icon, sizeof(w.icon), weather0["icon"] | "");
    w.tempC = num(main["temp"]);
    w.feelsLikeC = num(main["feels_like"]);
    w.humidityPct = num(main["humidity"]);
    w.pressureHpa = num(main["pressure"]);
    w.windMs = num(doc["wind"]["speed"]);
    w.windGustMs = num(doc["wind"]["gust"]);
    w.windDeg = doc["wind"]["deg"] | -1;
    w.cloudsPct = doc["clouds"]["all"] | -1;
    w.sunrise = doc["sys"]["sunrise"] | (int64_t)0;
    w.sunset = doc["sys"]["sunset"] | (int64_t)0;
    w.tzOffsetSec = doc["timezone"] | 0;
    w.lat = num(doc["coord"]["lat"]);
    w.lon = num(doc["coord"]["lon"]);
    w.valid = true;
    out = w;
    return true;
}

// Пример (сокращён): {"list":[{"dt":1765591200,"main":{"temp":-12.3},"pop":0.2}, ...],
//                     "city":{"timezone":18000}}
bool parseAirPollution(const char* json, size_t len, OutdoorAir& out, const char** error) {
    out = OutdoorAir{};
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "воздух на улице: ответ не JSON");
        return false;
    }
    JsonObjectConst item = doc["list"][0];
    if (item.isNull() || !item["main"]["aqi"].is<int>()) {
        setError(error, doc["message"] | "воздух на улице: нет list[0].main.aqi");
        return false;
    }
    out.aqi = item["main"]["aqi"] | 0;
    out.pm25 = num(item["components"]["pm2_5"]);
    out.pm10 = num(item["components"]["pm10"]);
    out.valid = out.aqi >= 1 && out.aqi <= 5;
    return out.valid;
}

bool parseForecast(const char* json, size_t len, Forecast& out, const char** error) {
    // Фильтр: из ~16 КБ ответа берём только нужные поля.
    JsonDocument filter;
    filter["list"][0]["dt"] = true;
    filter["list"][0]["main"]["temp"] = true;
    filter["list"][0]["pop"] = true;
    filter["city"]["timezone"] = true;
    filter["message"] = true;
    JsonDocument doc;
    if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) {
        setError(error, "прогноз: ответ не JSON");
        return false;
    }
    JsonArrayConst list = doc["list"];
    if (list.isNull() || list.size() == 0) {
        setError(error, doc["message"] | "прогноз: нет списка");
        return false;
    }
    Forecast f;
    f.tzOffsetSec = doc["city"]["timezone"] | 0;
    const int64_t firstDay = ((list[0]["dt"] | (int64_t)0) + f.tzOffsetSec) / 86400;
    int h = 0;
    for (JsonObjectConst item : list) {
        const int64_t t = item["dt"] | (int64_t)0;
        const float temp = num(item["main"]["temp"]);
        const int pop = item["pop"].is<float>() ? static_cast<int>(item["pop"].as<float>() * 100 + 0.5f) : -1;
        if (h < FORECAST_HOURS) {
            f.hours[h].time = t;
            f.hours[h].tempC = temp;
            f.hours[h].popPct = pop;
            ++h;
        }
        const int64_t day = (t + f.tzOffsetSec) / 86400;
        const int d = static_cast<int>(day - firstDay) - 1;  // 0 = завтра
        if (d < 0 || d >= FORECAST_DAYS || isnan(temp)) continue;
        ForecastDay& fd = f.days[d];
        fd.noon = day * 86400 + 43200 - f.tzOffsetSec;
        fd.minC = isnan(fd.minC) ? temp : fminf(fd.minC, temp);
        fd.maxC = isnan(fd.maxC) ? temp : fmaxf(fd.maxC, temp);
        if (pop > fd.popPct) fd.popPct = pop;
    }
    f.valid = h > 0;
    out = f;
    return f.valid;
}

// Пример: {"result":"success","time_last_update_unix":1765584151,
//          "rates":{"USD":1,"KZT":512.3,"RUB":79.1,"CNY":7.1,"EUR":0.86}}
bool parseCurrency(const char* json, size_t len, Currency& out, const char** error) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "курсы: ответ не JSON");
        return false;
    }
    const char* result = doc["result"] | "";
    if (strcmp(result, "success") != 0) {
        setError(error, "курсы: сервер вернул ошибку");
        return false;
    }
    JsonObjectConst rates = doc["rates"];
    const float kzt = num(rates["KZT"]);
    if (isnan(kzt) || kzt <= 0) {
        setError(error, "курсы: нет курса KZT");
        return false;
    }
    // Курсы даны «сколько единиц валюты за 1 USD». Тенге за 1 единицу валюты X
    // = (тенге за доллар) / (X за доллар).
    auto cross = [&](const char* code) {
        const float r = num(rates[code]);
        return (isnan(r) || r <= 0) ? NAN : kzt / r;
    };

    Currency c;
    c.usdKzt = kzt;
    c.eurKzt = cross("EUR");
    c.rubKzt = cross("RUB");
    c.cnyKzt = cross("CNY");
    c.updatedUnix = doc["time_last_update_unix"] | (int64_t)0;
    c.valid = true;
    out = c;
    return true;
}

// Ошибка CoinMarketCap: {"status":{"error_code":1002,"error_message":"API key missing."}}
static bool cmcError(const JsonDocument& doc, const char** error) {
    const int code = doc["status"]["error_code"] | 0;
    if (code != 0) {
        setError(error, doc["status"]["error_message"] | "CoinMarketCap: ошибка");
        return true;
    }
    return false;
}

// v3 quotes/latest: {"data":[{"id":1,"quote":[{"price":43000.1,"percent_change_24h":1.2}]},...]}
// Старый формат v2 (на всякий случай): "quote":{"USD":{...}}.
bool parseCryptoQuotes(const char* json, size_t len, Crypto& out, const char** error) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "крипта: ответ не JSON");
        return false;
    }
    if (cmcError(doc, error)) {
        return false;
    }

    int found = 0;
    for (JsonObjectConst item : doc["data"].as<JsonArrayConst>()) {
        const int id = item["id"] | 0;
        JsonVariantConst q = item["quote"];
        JsonObjectConst usd = q.is<JsonArrayConst>() ? q[0].as<JsonObjectConst>()
                                                     : q["USD"].as<JsonObjectConst>();
        if (usd.isNull()) {
            continue;
        }
        for (Coin& c : out.coins) {
            if (c.id == id) {
                c.priceUsd = num(usd["price"]);
                c.change24hPct = num(usd["percent_change_24h"]);
                if (!isnan(c.priceUsd)) {
                    ++found;
                }
            }
        }
    }
    if (found == 0) {
        setError(error, "крипта: ни одной цены в ответе");
        return false;
    }
    out.valid = true;
    return true;
}

// {"data":{"value":38,"value_classification":"Fear","update_time":"..."}}
bool parseFearGreed(const char* json, size_t len, Crypto& out, const char** error) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "страх/жадность: ответ не JSON");
        return false;
    }
    if (cmcError(doc, error)) {
        return false;
    }
    JsonVariantConst v = doc["data"]["value"];
    if (!v.is<int>()) {
        setError(error, "страх/жадность: нет значения");
        return false;
    }
    out.fearGreed = v.as<int>();
    copyText(out.fearGreedText, sizeof(out.fearGreedText),
             doc["data"]["value_classification"] | "");
    return true;
}

// {"data":{"altcoin_index":34,...}}
bool parseAltcoinIndex(const char* json, size_t len, Crypto& out, const char** error) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) {
        setError(error, "альтсезон: ответ не JSON");
        return false;
    }
    if (cmcError(doc, error)) {
        return false;
    }
    JsonVariantConst v = doc["data"]["altcoin_index"];
    if (!v.is<int>()) {
        setError(error, "альтсезон: нет значения");
        return false;
    }
    out.altcoinIndex = v.as<int>();
    return true;
}

const char* windDirection(int deg) {
    if (deg < 0) {
        return "—";
    }
    // 8 направлений по 45°, у каждого сектор ±22,5° вокруг центра.
    static const char* const names[8] = {"С", "СВ", "В", "ЮВ", "Ю", "ЮЗ", "З", "СЗ"};
    const int sector = ((deg % 360) * 2 + 45) / 90 % 8;  // (deg + 22.5) / 45 без дробей
    return names[sector];
}

const char* fearGreedRu(const char* text) {
    if (text == nullptr || text[0] == '\0') return "";
    if (strcasecmp(text, "Extreme fear") == 0) return "Сильный страх";
    if (strcasecmp(text, "Fear") == 0) return "Страх";
    if (strcasecmp(text, "Neutral") == 0) return "Нейтрально";
    if (strcasecmp(text, "Greed") == 0) return "Жадность";
    if (strcasecmp(text, "Extreme greed") == 0) return "Сильная жадность";
    return text;  // неизвестное — как прислал сервер
}

float hpaToMmHg(float hpa) {
    return hpa * 0.750062f;
}

size_t urlEncode(const char* in, char* out, size_t outSize) {
    static const char hex[] = "0123456789ABCDEF";
    size_t n = 0;
    if (outSize == 0) {
        return 0;
    }
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(in); *p; ++p) {
        const unsigned char c = *p;
        const bool plain = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
                           c == '~' || c == ',';
        if (plain) {
            if (n + 1 >= outSize) break;
            out[n++] = static_cast<char>(c);
        } else {
            if (n + 3 >= outSize) break;
            out[n++] = '%';
            out[n++] = hex[c >> 4];
            out[n++] = hex[c & 0x0F];
        }
    }
    out[n] = '\0';
    return n;
}

}  // namespace net_data
