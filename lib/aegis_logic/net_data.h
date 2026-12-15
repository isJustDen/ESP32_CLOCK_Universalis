// =============================================================================
//  net_data — данные из интернета и их разбор: погода, курсы валют, крипта
// =============================================================================
//  Что делает:
//    Структуры для погоды (OpenWeatherMap), курсов валют (open.er-api.com)
//    и крипты (CoinMarketCap), функции, которые достают нужные поля из
//    ответа сервера (JSON), и мелкие помощники: направление ветра словами,
//    долгота дня, кодирование города для адреса.
//
//  Почему так:
//    - Перенесено из v1 (WeatherFetcher, CurrencyFetcher, CryptoFetcher),
//      но разбор отделён от сети: функции получают готовый текст ответа.
//      Поэтому их можно проверить тестами на примерах ответов, без Wi-Fi.
//    - ArduinoJson 7: JsonDocument сам подбирает память
//      (DynamicJsonDocument из v1 устарел).
//    - Строки — массивы char фиксированной длины, а не String: структура
//      копируется целиком в общее состояние, без выделения памяти.
//    - Частичные данные не выбрасываем (в v1 одна ошибка прятала всё
//      за «NO DATA»): что пришло, то и показываем, остальное = NAN.
//
//  С чем связан:
//    src/services/net_task (скачивает и вызывает parse...),
//    src/core/state (хранит результат), экраны «Погода» и «Рынки».
//
//  Как проверить:
//    test/test_net_data: примеры настоящих ответов серверов.
// =============================================================================
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

namespace net_data {

// --- Погода (OpenWeatherMap, текущая) ----------------------------------------
struct Weather {
    bool valid = false;
    char city[48] = "";
    char description[48] = "";   // «пасмурно» (lang=ru)
    char icon[8] = "";           // код значка: «04n»
    float tempC = NAN;
    float feelsLikeC = NAN;
    float humidityPct = NAN;
    float pressureHpa = NAN;
    float windMs = NAN;
    float windGustMs = NAN;
    int windDeg = -1;
    int cloudsPct = -1;
    int64_t sunrise = 0;         // UTC, секунды с 1970
    int64_t sunset = 0;
    int32_t tzOffsetSec = 0;     // сдвиг пояса города от UTC
    float lat = NAN;             // координаты города: для запроса воздуха на улице
    float lon = NAN;
};

// --- Воздух на улице (OpenWeatherMap /air_pollution, тот же ключ) -------------
struct OutdoorAir {
    bool valid = false;
    int aqi = 0;                 // 1 хорошо, 2 удовлетворительно, 3 средне, 4 плохо, 5 очень плохо
    float pm25 = NAN;            // мкг/м³
    float pm10 = NAN;
};

bool parseAirPollution(const char* json, size_t len, OutdoorAir& out, const char** error = nullptr);

// --- Прогноз (OpenWeatherMap /forecast: точки через 3 часа на 5 дней) --------
constexpr int FORECAST_HOURS = 8;   // ближайшие сутки: 8 точек по 3 часа
constexpr int FORECAST_DAYS = 4;    // завтра и ещё 3 дня

struct ForecastPoint {
    int64_t time = 0;            // UTC, секунды с 1970
    float tempC = NAN;
    int popPct = -1;             // вероятность осадков, %
};

struct ForecastDay {
    int64_t noon = 0;            // UTC полдня этого дня (для дня недели)
    float minC = NAN;
    float maxC = NAN;
    int popPct = -1;             // самая большая вероятность осадков за день
};

struct Forecast {
    bool valid = false;
    int32_t tzOffsetSec = 0;     // сдвиг пояса города от UTC
    ForecastPoint hours[FORECAST_HOURS];
    ForecastDay days[FORECAST_DAYS];
};

// --- Курсы валют (open.er-api.com, база USD) ---------------------------------
struct Currency {
    bool valid = false;
    float usdKzt = NAN;          // сколько тенге за 1 доллар
    float eurKzt = NAN;
    float rubKzt = NAN;          // кросс-курс через доллар
    float cnyKzt = NAN;
    int64_t updatedUnix = 0;     // когда сервер обновил курсы
};

// --- Крипта (CoinMarketCap) ---------------------------------------------------
constexpr int COIN_COUNT = 5;

struct Coin {
    int id;                      // ID монеты в CoinMarketCap
    const char* symbol;
    float priceUsd = NAN;
    float change24hPct = NAN;
};

struct Crypto {
    bool valid = false;          // есть хотя бы одна цена
    Coin coins[COIN_COUNT] = {
        {1, "BTC"}, {1027, "ETH"}, {5426, "SOL"}, {52, "XRP"}, {1975, "LINK"},
    };
    int fearGreed = -1;          // 0..100, -1 = нет данных
    char fearGreedText[24] = ""; // «Extreme fear» и т. п. (по-английски от сервера)
    int altcoinIndex = -1;       // 0..100: 75+ = «сезон альткоинов»
};

// Список ID для запроса цен: «1,1027,5426,52,1975».
const char* coinIdList();

// --- Разбор ответов. true — нужные поля найдены. -------------------------------
// error (если не nullptr) получает короткое описание ошибки.
bool parseWeather(const char* json, size_t len, Weather& out, const char** error = nullptr);
// Дни группируются по местной дате города; сегодняшний день пропускается,
// в days — следующие FORECAST_DAYS.
bool parseForecast(const char* json, size_t len, Forecast& out, const char** error = nullptr);
bool parseCurrency(const char* json, size_t len, Currency& out, const char** error = nullptr);
// Цены: заполняет найденные монеты, остальные не трогает.
bool parseCryptoQuotes(const char* json, size_t len, Crypto& out, const char** error = nullptr);
bool parseFearGreed(const char* json, size_t len, Crypto& out, const char** error = nullptr);
bool parseAltcoinIndex(const char* json, size_t len, Crypto& out, const char** error = nullptr);

// --- Помощники ------------------------------------------------------------------
// Направление ветра словами: 0° = «С», 90° = «В», ... (откуда дует).
const char* windDirection(int deg);

// Перевод названия индекса страха и жадности: «Extreme fear» -> «Сильный страх».
const char* fearGreedRu(const char* text);

// Давление: гПа -> мм рт. ст.
float hpaToMmHg(float hpa);

// Кодирование для адреса: «Петропавловск» -> «%D0%9F...», пробел -> «%20».
// Возвращает длину результата; результат обрезается по размеру буфера.
size_t urlEncode(const char* in, char* out, size_t outSize);

}  // namespace net_data
