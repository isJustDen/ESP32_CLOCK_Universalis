// led_logic.cpp — описание модуля в led_logic.h

#include "led_logic.h"

namespace led_logic {

Rgb baseColor(air_quality::Level level, bool radAlarm, uint32_t phaseMs) {
    if (radAlarm) {
        // Полсекунды горит, полсекунды нет: тревогу видно сразу.
        return (phaseMs % 1000) < 500 ? Rgb{255, 0, 0} : Rgb{0, 0, 0};
    }
    switch (level) {
        case air_quality::Level::Good: return Rgb{0, 255, 0};
        case air_quality::Level::Moderate: return Rgb{255, 160, 0};
        case air_quality::Level::Bad: return Rgb{255, 0, 0};
        default: return Rgb{0, 0, 0};
    }
}

Rgb scale(Rgb c, uint8_t brightness) {
    // +127 — округление, а не отбрасывание: яркость 1 не гасит цвет 255.
    auto s = [brightness](uint8_t v) {
        return static_cast<uint8_t>((static_cast<uint16_t>(v) * brightness + 127) / 255);
    };
    return Rgb{s(c.r), s(c.g), s(c.b)};
}

}  // namespace led_logic
