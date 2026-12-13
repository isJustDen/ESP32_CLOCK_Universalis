// theme.cpp — описание модуля в theme.h

#include "theme.h"

#include "ui/fonts.h"

namespace theme {

lv_color_t bg() { return lv_color_hex(0x0E1116); }
lv_color_t card() { return lv_color_hex(0x1A2029); }
lv_color_t cardHi() { return lv_color_hex(0x242C38); }
lv_color_t accent() { return lv_color_hex(0x2EC4B6); }
lv_color_t text() { return lv_color_hex(0xE8EDF2); }
lv_color_t muted() { return lv_color_hex(0x8A96A3); }
lv_color_t good() { return lv_color_hex(0x3DDC84); }
lv_color_t warn() { return lv_color_hex(0xFFB020); }
lv_color_t bad() { return lv_color_hex(0xFF4D4F); }

lv_color_t levelColor(air_quality::Level level) {
    switch (level) {
        case air_quality::Level::Good: return good();
        case air_quality::Level::Moderate: return warn();
        case air_quality::Level::Bad: return bad();
        default: return muted();
    }
}

void apply(lv_obj_t* screen) {
    lv_obj_set_style_bg_color(screen, bg(), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen, text(), 0);
    lv_obj_set_style_text_font(screen, fonts::normal(), 0);
}

lv_obj_t* box(lv_obj_t* parent, int32_t w, int32_t h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_scrollable(o, false);
    return o;
}

lv_obj_t* cardBox(lv_obj_t* parent, int32_t w, int32_t h) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_bg_color(o, card(), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_radius(o, 14, 0);
    lv_obj_set_style_pad_all(o, 10, 0);
    lv_obj_set_style_shadow_width(o, 0, 0);
    lv_obj_set_scrollable(o, false);
    // Карточка не ловит нажатия: иначе мешала бы листать страницы.
    lv_obj_set_clickable(o, false);
    return o;
}

lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, const char* txt) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, txt);
    return l;
}

lv_obj_t* button(lv_obj_t* parent, const char* txt, lv_event_cb_t cb, void* userData, bool primary) {
    lv_obj_t* b = lv_button_create(parent);
    lv_obj_set_style_bg_color(b, primary ? accent() : cardHi(), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(primary ? 0x23998E : 0x323C4A), LV_STATE_PRESSED);
    lv_obj_set_style_radius(b, 12, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_pad_hor(b, 16, 0);
    lv_obj_set_style_pad_ver(b, 10, 0);
    lv_obj_set_style_min_height(b, 44, 0);  // под палец
    lv_obj_t* l = label(b, fonts::small(), primary ? lv_color_hex(0x06201D) : text(), txt);
    lv_obj_center(l);
    if (cb != nullptr) lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, userData);
    return b;
}

}  // namespace theme
