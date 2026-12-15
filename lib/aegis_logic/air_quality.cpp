// air_quality.cpp — описание модуля в air_quality.h

#include "air_quality.h"

namespace air_quality {

Level rateUpper(float value, const UpperLimit& limit) {
    if (isnan(value)) {
        return Level::Unknown;
    }
    if (value < limit.goodBelow) {
        return Level::Good;
    }
    if (value <= limit.badAbove) {
        return Level::Moderate;
    }
    return Level::Bad;
}

Level rateBand(float value, const Band& band) {
    if (isnan(value)) {
        return Level::Unknown;
    }
    if (value >= band.goodMin && value <= band.goodMax) {
        return Level::Good;
    }
    if (value >= band.okMin && value <= band.okMax) {
        return Level::Moderate;
    }
    return Level::Bad;
}

// Совет для показателя, который определил итог. Тексты из ТЗ.
// Для «коридора» совет зависит от стороны: жарко или холодно, сухо или сыро.
static const char* adviceFor(Param p, float value, const Thresholds& t) {
    switch (p) {
        case Param::Co2:
            return "Проветрить";
        case Param::Pm25:
            return "Закрыть окно, включить очиститель";
        case Param::VocIndex:
            return "Проветрить, искать источник запаха";
        case Param::NoxIndex:
            return "Проверить плиту и вытяжку";
        case Param::Temperature:
            return value > t.temperature.goodMax ? "Жарко: проветрить" : "Холодно: включить отопление";
        case Param::Humidity:
            return value > t.humidity.goodMax ? "Сыро: проветрить" : "Сухо: включить увлажнитель";
        case Param::None:
        default:
            return "";
    }
}

Result evaluate(const Readings& r, const Thresholds& t) {
    // Все показатели в порядке важности. Если два показателя одинаково
    // плохие, остаётся тот, что раньше в списке (сравниваем строгим «>»).
    struct Item {
        Param param;
        float value;
        Level level;
    };
    const Item items[] = {
        {Param::Co2,         r.co2Ppm,       rateUpper(r.co2Ppm, t.co2)},
        {Param::Pm25,        r.pm25,         rateUpper(r.pm25, t.pm25)},
        {Param::VocIndex,    r.vocIndex,     rateUpper(r.vocIndex, t.voc)},
        {Param::NoxIndex,    r.noxIndex,     rateUpper(r.noxIndex, t.nox)},
        {Param::Temperature, r.temperatureC, rateBand(r.temperatureC, t.temperature)},
        {Param::Humidity,    r.humidityPct,  rateBand(r.humidityPct, t.humidity)},
    };

    Result result;
    for (const Item& it : items) {
        if (it.level > result.overall) {
            result.overall = it.level;
            result.worst = it.param;
            result.worstValue = it.value;
        }
    }

    if (result.overall == Level::Good) {
        // Всё в норме: «худшего» показателя нет, совет общий.
        result.worst = Param::None;
        result.worstValue = NAN;
        result.advice = "Воздух в норме";
    } else if (result.overall == Level::Unknown) {
        result.advice = "Датчики ещё не готовы";
    } else {
        result.advice = adviceFor(result.worst, result.worstValue, t);
    }
    return result;
}

const char* levelName(Level level) {
    switch (level) {
        case Level::Good:     return "Хорошо";
        case Level::Moderate: return "Умеренно";
        case Level::Bad:      return "Плохо";
        case Level::Unknown:
        default:              return "Нет данных";
    }
}

const char* levelNameEn(Level level) {
    switch (level) {
        case Level::Good:     return "Good";
        case Level::Moderate: return "Moderate";
        case Level::Bad:      return "Poor";
        case Level::Unknown:
        default:              return "No data";
    }
}

const char* adviceEn(const Result& r, const Thresholds& t) {
    if (r.overall == Level::Good) return "Air is fine";
    if (r.overall == Level::Unknown) return "Sensors are warming up";
    switch (r.worst) {
        case Param::Co2: return "Open a window";
        case Param::Pm25: return "Close the window, turn on the purifier";
        case Param::VocIndex: return "Ventilate, look for the source of the smell";
        case Param::NoxIndex: return "Check the stove and the hood";
        case Param::Temperature:
            return r.worstValue > t.temperature.goodMax ? "Too hot: ventilate" : "Too cold: turn on heating";
        case Param::Humidity:
            return r.worstValue > t.humidity.goodMax ? "Too humid: ventilate" : "Too dry: turn on a humidifier";
        default: return "";
    }
}

}  // namespace air_quality
