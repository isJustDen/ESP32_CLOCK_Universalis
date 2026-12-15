// =============================================================================
//  Радио: что играет, кнопки, громкость, список станций
// =============================================================================
//  Слева карточка «сейчас играет» с кнопками ◀ ■ ▶ и ползунком громкости,
//  справа список станций: нажал — играет. Громкость сохраняется в
//  настройки, когда палец отпустил ползунок (а не на каждом шаге).
//  Внизу списка «Мои станции»: удалить станцию или добавить свою по адресу
//  потока (экранная клавиатура). Список хранится в настройке radio
//  («Имя|адрес;Имя|адрес»), её же можно править в вебе.
// =============================================================================

#include <Arduino.h>
#include <stdint.h>

#include "audio_dsp.h"
#include "core/settings.h"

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
    lv_obj_t* info;      // формат и битрейт потока
    lv_obj_t* vol;
    lv_obj_t* volLabel;
    bool dragging;
    uint32_t builtVersion;  // версия списка станций, по которой построена страница
    lv_obj_t* name2;     // окно «Добавить»: поля имени и адреса
    lv_obj_t* url2;
    lv_obj_t* kb;
} R;

// --- Мои станции: собрать строку настройки и сохранить -----------------------------
// skip — номер удаляемой станции (-1 — никого), extraName/extraUrl — новая.
// Станция будильника хранится номером (alarmst): при удалении станции выше
// номер сдвигаем, иначе будильник тихо заиграл бы соседнюю.
static void saveStations(int skip, const char* extraName, const char* extraUrl) {
    if (skip >= 0) {
        const String st = settings::get().alarmStation;
        const int alarmNo = st.length() ? st.toInt() : 1;
        if (alarmNo > skip + 1) {
            settings::set("alarmst", String(alarmNo - 1));
        } else if (alarmNo == skip + 1) {
            settings::set("alarmst", "1");
            app::toast(t("Будильник переключён на станцию 1", "The alarm now uses station 1"));
        }
    }
    String out;
    char name[32], url[160];
    for (int i = 0; i < audio::stationCount(); ++i) {
        if (i == skip) continue;
        audio::stationName(i, name, sizeof(name));
        audio::stationUrl(i, url, sizeof(url));
        if (out.length()) out += ';';
        out += name;
        out += '|';
        out += url;
    }
    if (extraName != nullptr) {
        if (out.length()) out += ';';
        out += extraName;
        out += '|';
        out += extraUrl;
    }
    settings::set("radio", out);  // audio перечитает список, страница пересоберётся
}

static uint32_t s_panelVersion = 0;  // версия списка, когда открыли «Мои станции»

static void deleteStationCb(lv_event_t* e) {
    // Пока окно было открыто, список могли поменять в вебе: номер уже не тот.
    if (audio::stationsVersion() != s_panelVersion) {
        app::closePanel();
        app::toast(t("Список станций изменился, открой окно заново", "The station list changed, open it again"));
        return;
    }
    saveStations(static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e))), nullptr, nullptr);
    app::closePanel();
}

static void focusCb(lv_event_t* e) {
    lv_keyboard_set_textarea(R.kb, static_cast<lv_obj_t*>(lv_event_get_target(e)));
}

static void addStationCb(lv_event_t*) {
    // «|» и «;» — разделители в настройке: в имени заменяем пробелом.
    char name[32];
    snprintf(name, sizeof(name), "%s", lv_textarea_get_text(R.name2));
    for (char* c = name; *c; ++c) {
        if (*c == '|' || *c == ';') *c = ' ';
    }
    const char* url = lv_textarea_get_text(R.url2);
    const bool urlOk = (strncmp(url, "http://", 7) == 0 || strncmp(url, "https://", 8) == 0) &&
                       strchr(url, ';') == nullptr && strchr(url, '|') == nullptr;
    if (name[0] == '\0' || !urlOk || audio::stationCount() >= audio_dsp::MAX_STATIONS) {
        lv_obj_set_style_border_color(urlOk ? R.name2 : R.url2, theme::bad(), 0);
        lv_obj_set_style_border_width(urlOk ? R.name2 : R.url2, 2, 0);
        return;
    }
    audio::playNewestAfterReload();
    saveStations(-1, name, url);
    app::toast(t("Включаю новую станцию. Тишина 10 секунд — адрес не работает",
                 "Playing the new station. Silence for 10 s means the address does not work"));
    app::closePanel();  // окно «Добавить»
    app::closePanel();  // окно «Мои станции»
}

static lv_obj_t* field(lv_obj_t* parent, const char* hint, int maxLen) {
    lv_obj_t* ta = lv_textarea_create(parent);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, maxLen);
    lv_textarea_set_placeholder_text(ta, hint);
    lv_obj_set_width(ta, 456);
    lv_obj_set_style_text_font(ta, fonts::small(), 0);
    lv_obj_set_style_bg_color(ta, theme::card(), 0);
    lv_obj_add_event_cb(ta, focusCb, LV_EVENT_FOCUSED, nullptr);
    return ta;
}

static void openAddStation(lv_event_t*) {
    lv_obj_t* c = app::openPanel(t("Добавить станцию", "Add a station"));
    if (c == nullptr) return;
    R.name2 = field(c, t("Название", "Name"), 31);
    R.url2 = field(c, t("Адрес потока: http://...", "Stream address: http://..."), 159);
    lv_textarea_set_text(R.url2, "http://");
    lv_obj_t* ok = theme::button(c, t(LV_SYMBOL_OK "  Сохранить", LV_SYMBOL_OK "  Save"), addStationCb);
    lv_obj_set_width(ok, 456);
    R.kb = lv_keyboard_create(lv_obj_get_parent(c));
    lv_obj_set_size(R.kb, 480, 160);
    lv_obj_align(R.kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(R.kb, &lv_font_montserrat_20, 0);
    lv_obj_set_style_bg_color(R.kb, theme::bg(), 0);
    lv_obj_set_style_bg_color(R.kb, theme::cardHi(), LV_PART_ITEMS);
    lv_obj_set_style_text_color(R.kb, theme::text(), LV_PART_ITEMS);
    lv_keyboard_set_textarea(R.kb, R.name2);
    lv_obj_add_event_cb(R.kb, addStationCb, LV_EVENT_READY, nullptr);
    lv_obj_add_state(R.name2, LV_STATE_FOCUSED);
}

static void openMyStations(lv_event_t*) {
    lv_obj_t* c = app::openPanel(t("Мои станции", "My stations"));
    if (c == nullptr) return;
    s_panelVersion = audio::stationsVersion();
    const int n = audio::stationCount();
    if (n < audio_dsp::MAX_STATIONS) {
        lv_obj_t* add = theme::button(c, t(LV_SYMBOL_PLUS "  Добавить по адресу потока",
                                           LV_SYMBOL_PLUS "  Add by stream address"), openAddStation);
        lv_obj_set_width(add, 456);
    }
    for (int i = 0; i < n; ++i) {
        lv_obj_t* row = theme::cardBox(c, 456, 52);
        lv_obj_set_style_pad_ver(row, 4, 0);
        char name[32];
        audio::stationName(i, name, sizeof(name));
        lv_obj_t* l = theme::label(row, fonts::small(), theme::text(), name);
        lv_obj_set_width(l, 360);
        lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
        if (n > 1) {  // последнюю не удаляем: пустой список вернул бы встроенные
            lv_obj_t* del = theme::button(row, LV_SYMBOL_TRASH, deleteStationCb,
                                          reinterpret_cast<void*>(static_cast<intptr_t>(i)), false);
            lv_obj_set_size(del, 48, 40);
            lv_obj_set_style_min_height(del, 40, 0);
            lv_obj_align(del, LV_ALIGN_RIGHT_MID, 0, 0);
        }
    }
}

static void refreshRadio() {
    // Список станций поменялся (с экрана или в вебе) — пересобрать страницы.
    if (audio::stationsVersion() != R.builtVersion) {
        app::requestRebuild();
        return;
    }
    const state::Snapshot s = state::get();
    if (s.radioIndex >= 0) {
        lv_label_set_text(R.name, s.radioName);
        lv_label_set_text(R.title, s.streamTitle[0] ? s.streamTitle : "");
        lv_label_set_text(R.info, s.streamInfo);
    } else {
        lv_label_set_text(R.name, t("Радио выключено", "Radio is off"));
        lv_label_set_text(R.title, t("Выбери станцию справа", "Pick a station on the right"));
        lv_label_set_text(R.info, "");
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
    R.info = theme::label(card, fonts::small(), theme::muted(), "");
    lv_obj_set_pos(R.info, 0, 56);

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
    R.builtVersion = audio::stationsVersion();
    lv_obj_t* mine = theme::button(list, t(LV_SYMBOL_EDIT "  Мои станции", LV_SYMBOL_EDIT "  My stations"),
                                   openMyStations, nullptr, false);
    lv_obj_set_width(mine, 200);
    app::onRefresh(tile, refreshRadio);
}

}  // namespace pages
