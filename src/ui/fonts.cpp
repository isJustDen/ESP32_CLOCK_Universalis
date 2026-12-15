// fonts.cpp — описание модуля в fonts.h

#include "fonts.h"

#include <Arduino.h>

// Начало и конец вшитого файла. Имена символов строит сборщик из пути
// assets/fonts/Montserrat-Medium.ttf: «/», «.», «-» заменяются на «_».
extern const uint8_t ttfStart[] asm("_binary_assets_fonts_Montserrat_Medium_ttf_start");
extern const uint8_t ttfEnd[] asm("_binary_assets_fonts_Montserrat_Medium_ttf_end");

namespace fonts {

// Сколько разных букв каждого размера держать в кэше уже нарисованными.
// Цифры, латиница и русский алфавит с запасом.
static constexpr size_t GLYPH_CACHE = 160;

static const lv_font_t* s_small = &lv_font_montserrat_14;
static const lv_font_t* s_normal = &lv_font_montserrat_20;
static const lv_font_t* s_large = &lv_font_montserrat_28;
static const lv_font_t* s_huge = &lv_font_montserrat_48;

// Создаёт шрифт нужного размера; при неудаче возвращает запасной.
static const lv_font_t* make(int32_t size, const lv_font_t* fallback) {
    const size_t len = static_cast<size_t>(ttfEnd - ttfStart);
    lv_font_t* f = lv_tiny_ttf_create_data_ex(ttfStart, len, size, LV_FONT_KERNING_NORMAL,
                                              GLYPH_CACHE);
    if (f == nullptr) {
        Serial.printf("Шрифты: не создался размер %ld, будет латинский\n", (long)size);
        return fallback;
    }
    f->fallback = fallback;  // значки LV_SYMBOL_... из встроенного шрифта
    return f;
}

void begin() {
    s_small = make(16, &lv_font_montserrat_14);
    s_normal = make(22, &lv_font_montserrat_20);
    s_large = make(30, &lv_font_montserrat_28);
    s_huge = make(72, &lv_font_montserrat_48);
    Serial.printf("Шрифты: готовы (TTF %u КБ во флеш)\n",
                  (unsigned)((ttfEnd - ttfStart) / 1024));
}

const lv_font_t* small() { return s_small; }
const lv_font_t* normal() { return s_normal; }
const lv_font_t* large() { return s_large; }
const lv_font_t* huge() { return s_huge; }

}  // namespace fonts
