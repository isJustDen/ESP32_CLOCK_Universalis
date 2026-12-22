// reminders.cpp — описание модуля в reminders.h

#include "reminders.h"

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include <time.h>

#include "core/alerts.h"
#include "core/i18n.h"
#include "core/state.h"
#include "services/audio.h"
#include "telegram_data.h"

namespace reminders {

static constexpr time_t MIN_VALID_TIME = 1735689600;  // 2025-01-01

static Item s_items[MAX];
static int s_count = 0;
static SemaphoreHandle_t s_mutex = nullptr;
static volatile uint32_t s_version = 0;  // меняется под мьютексом
static constexpr uint32_t LATE_S = 5 * 60;  // опоздание больше — «пропущено»

// Список всегда отсортирован по времени: ближайшее — первое.
static void sortItems() {
    for (int i = 1; i < s_count; ++i) {
        Item x = s_items[i];
        int j = i - 1;
        while (j >= 0 && s_items[j].when > x.when) {
            s_items[j + 1] = s_items[j];
            --j;
        }
        s_items[j + 1] = x;
    }
}

static void save() {
    s_version = s_version + 1;
    Preferences p;
    p.begin("rem", false);
    p.putBytes("list", s_items, sizeof(Item) * s_count);
    p.end();
}

static void load() {
    Preferences p;
    p.begin("rem", true);
    const size_t len = p.getBytesLength("list");
    if (len > 0 && len % sizeof(Item) == 0 && len <= sizeof(s_items)) {
        p.getBytes("list", s_items, len);
        s_count = static_cast<int>(len / sizeof(Item));
        for (int i = 0; i < s_count; ++i) s_items[i].text[TEXT_SIZE - 1] = '\0';
        sortItems();
    }
    p.end();
}

bool add(uint32_t when, const char* text) {
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME || when <= static_cast<uint32_t>(now)) return false;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool ok = s_count < MAX;
    if (ok) {
        Item& it = s_items[s_count++];
        it.when = when;
        snprintf(it.text, sizeof(it.text), "%s", text && *text ? text : i18n::t("Напоминание", "Reminder"));
        telegram_data::trimUtf8(it.text);  // длинный текст обрезан — без половины буквы в конце
        sortItems();
        save();
    }
    xSemaphoreGive(s_mutex);
    if (ok) Serial.printf("Напоминание добавлено, через %lu мин\n", (unsigned long)((when - now) / 60));
    return ok;
}

int list(Item* out, int max) {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const int n = s_count < max ? s_count : max;
    memcpy(out, s_items, sizeof(Item) * n);
    xSemaphoreGive(s_mutex);
    return n;
}

uint32_t version() { return s_version; }

bool remove(const Item& item) {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    int index = 0;
    while (index < s_count && (s_items[index].when != item.when || strcmp(s_items[index].text, item.text) != 0)) {
        ++index;
    }
    const bool ok = index < s_count;
    if (ok) {
        memmove(&s_items[index], &s_items[index + 1], sizeof(Item) * (s_count - index - 1));
        --s_count;
        save();
    }
    xSemaphoreGive(s_mutex);
    return ok;
}

static void fire(const Item& it, time_t now) {
    Serial.println("Напоминание: сработало");  // текст в лог не пишем: он личный
    // Часы были выключены в нужный момент: сказать, что это не «сейчас».
    char text[sizeof(state::Snapshot::reminderText)];
    char late[48] = "";
    if (static_cast<uint32_t>(now) - it.when > LATE_S) {
        const time_t when = it.when;
        struct tm w, n;
        localtime_r(&when, &w);
        localtime_r(&now, &n);
        if (w.tm_yday == n.tm_yday && w.tm_year == n.tm_year) {
            snprintf(late, sizeof(late), i18n::t(" (пропущено, было в %02d:%02d)", " (missed, was at %02d:%02d)"),
                     w.tm_hour, w.tm_min);
        } else {
            snprintf(late, sizeof(late),
                     i18n::t(" (пропущено, было %02d.%02d в %02d:%02d)", " (missed, was on %02d.%02d at %02d:%02d)"),
                     w.tm_mday, w.tm_mon + 1, w.tm_hour, w.tm_min);
        }
    }
    snprintf(text, sizeof(text), "%s%s", it.text, late);
    alerts::post("🔔 %s", text);
    audio::beep();
    state::modify([&](state::Snapshot& s) {
        snprintf(s.reminderText, sizeof(s.reminderText), "%s", text);
        s.reminderSeq++;
    });
}

static void taskBody(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        const time_t now = time(nullptr);
        if (now < MIN_VALID_TIME) continue;
        Item due;
        bool have = false;
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        if (s_count > 0 && s_items[0].when <= static_cast<uint32_t>(now)) {
            due = s_items[0];
            memmove(&s_items[0], &s_items[1], sizeof(Item) * (s_count - 1));
            --s_count;
            save();
            have = true;
        }
        xSemaphoreGive(s_mutex);
        if (have) fire(due, now);  // по одному за проход: несколько подряд — раз в 2 с
    }
}

void start() {
    s_mutex = xSemaphoreCreateMutex();
    load();
    // Ядро 0, приоритет 1: работы мало.
    xTaskCreatePinnedToCore(taskBody, "remind", 3072, nullptr, 1, nullptr, 0);
}

}  // namespace reminders
