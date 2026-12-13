// =============================================================================
//  Радио: что играет, кнопки, громкость, список станций
// =============================================================================
//  Слева карточка «сейчас играет» с кнопками ◀ ■ ▶ и ползунком громкости,
//  справа список станций: нажал — играет. Громкость сохраняется в
//  настройки, когда палец отпустил ползунок (а не на каждом шаге).
// =============================================================================

#include <stdint.h>

#include "core/i18n.h"
#include "core/state.h"
#include "services/audio.h"
#include "ui/app.h"
#include "ui/fonts.h"
#include "ui/pages/pages.h"
#include "ui/theme.h"

namespace pages {

using i18n::t;

static struct {
    lv_obj_t* name;
    lv_obj_t* title;
    lv_obj_t* vol;
    lv_obj_t* volLabel;
    bool dragging;
} R;

static void refreshRadio() {
    const state::Snapshot s = state::get();
    if (s.radioIndex >= 0) {
        lv_label_set_text(R.name, s.radioName);
        lv_label_set_text(R.title, s.streamTitle[0] ? s.streamTitle : "");
    } else {
        lv_label_set_text(R.name, t("Радио выключено", "Radio is off"));
        lv_label_set_text(R.title, t("Выбери станцию справа", "Pick a station on the right"));
    }
    if (!R.dragging) {
        lv_slider_set_value(R.vol, s.volume, LV_ANIM_OFF);
    }
    lv_label_set_text_fmt(R.volLabel, t("Громкость %d", "Volume %d"), (int)lv_slider_get_value(R.vol));
}

static void stationCb(lv_event_t* e) {
    audio::radioPlay(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))));
}
static void prevCb(lv_event_t*) { audio::radioNext(-1); }
static void nextCb(lv_event_t*) { audio::radioNext(1); }
static void stopCb(lv_event_t*) { audio::radioStop(); }

static void volCb(lv_event_t* e) {
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) R.dragging = true;
    if (code == LV_EVENT_VALUE_CHANGED) audio::setVolumeTemporary(lv_slider_get_value(R.vol));
    if (code == LV_EVENT_RELEASED) {
        R.dragging = false;
        audio::setVolume(lv_slider_get_value(R.vol));  // запомнить в настройках
    }
}

void buildRadio(lv_obj_t* tile) {
    R.dragging = false;
    lv_obj_t* card = theme::cardBox(tile, 236, 246);
    lv_obj_align(card, LV_ALIGN_TOP_LEFT, 12, 4);
    R.name = theme::label(card, fonts::normal(), theme::text(), "");
    lv_obj_set_width(R.name, 210);
    lv_label_set_long_mode(R.name, LV_LABEL_LONG_MODE_DOTS);
    R.title = theme::label(card, fonts::small(), theme::accent(), "");
    lv_obj_set_width(R.title, 210);
    lv_label_set_long_mode(R.title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_pos(R.title, 0, 34);

    lv_obj_t* row = theme::box(card, 216, 52);
    lv_obj_set_pos(row, 0, 82);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t* b;
    b = theme::button(row, LV_SYMBOL_PREV, prevCb, nullptr, false);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);
    b = theme::button(row, LV_SYMBOL_STOP, stopCb, nullptr, true);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);
    b = theme::button(row, LV_SYMBOL_NEXT, nextCb, nullptr, false);
    lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &lv_font_montserrat_20, 0);

    R.volLabel = theme::label(card, fonts::small(), theme::muted(), "");
    lv_obj_set_pos(R.volLabel, 0, 150);
    R.vol = lv_slider_create(card);
    lv_obj_set_width(R.vol, 200);
    lv_slider_set_range(R.vol, 0, 21);
    lv_obj_set_pos(R.vol, 6, 190);
    lv_obj_set_style_bg_color(R.vol, theme::accent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(R.vol, theme::accent(), LV_PART_KNOB);
    lv_obj_add_event_cb(R.vol, volCb, LV_EVENT_ALL, nullptr);

    // Список станций прокручивается вертикально внутри страницы.
    lv_obj_t* list = lv_obj_create(tile);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 210, 250);
    lv_obj_align(list, LV_ALIGN_TOP_RIGHT, -12, 4);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    for (int i = 0; i < audio::stationCount(); ++i) {
        char name[32];
        audio::stationName(i, name, sizeof(name));
        lv_obj_t* sb = theme::button(list, name, stationCb, reinterpret_cast<void*>(static_cast<intptr_t>(i)), false);
        lv_obj_set_width(sb, 200);
    }
    app::onRefresh(tile, refreshRadio);
}

}  // namespace pages
