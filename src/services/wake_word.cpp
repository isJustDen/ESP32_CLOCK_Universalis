// wake_word.cpp — описание модуля в wake_word.h

#include "wake_word.h"

#include <Arduino.h>
#include <esp_partition.h>

#include "esp32-hal-sr.h"  // ESP-SR из ядра Arduino (библиотека ESP_SR)

namespace wake_word {

static FillFn s_fill = nullptr;
static WakeFn s_onWake = nullptr;
static bool s_running = false;
static bool s_paused = false;

// ESP-SR зовёт это из своей задачи чтения звука.
static esp_err_t onFill(void*, void* out, size_t len, size_t* bytesRead, uint32_t) {
    return s_fill(out, len, bytesRead);
}

static void onEvent(void*, sr_event_t event, int, int) {
    if (event == SR_EVENT_WAKEWORD) {
        Serial.println("Слово-активатор: услышал «Hi ESP»");
        s_onWake();
    }
}

// Модель записана? Файл srmodels.bin начинается с числа моделей (1..20).
// Пустой раздел флеш — 0xFFFFFFFF.
static bool modelPresent() {
    const esp_partition_t* part =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
    if (part == nullptr) {
        Serial.println("Слово-активатор: в таблице разделов нет раздела model");
        return false;
    }
    uint32_t count = 0;
    if (esp_partition_read(part, 0, &count, sizeof(count)) != ESP_OK || count == 0 || count > 20) {
        Serial.println("Слово-активатор: модель не прошита. Один раз: pio run -e aegisdesk -t srmodels");
        return false;
    }
    Serial.printf("Слово-активатор: модель найдена (%lu шт.)\n", (unsigned long)count);
    return true;
}

bool start(FillFn fill, WakeFn onWake) {
    if (s_running) {
        return true;
    }
    s_fill = fill;
    s_onWake = onWake;
    if (!modelPresent()) {
        return false;
    }
    // "M" — один канал микрофона, без канала опоры для подавления эха.
    // Команды MultiNet не нужны: после слова фраза уходит на сервер.
    const esp_err_t err = sr_start(onFill, nullptr, SR_CHANNELS_MONO, SR_MODE_WAKEWORD, "M",
                                   nullptr, 0, onEvent, nullptr);
    if (err != ESP_OK) {
        Serial.printf("Слово-активатор: не запустился (ошибка %d)\n", err);
        return false;
    }
    s_running = true;
    s_paused = false;
    Serial.println("Слово-активатор: слушаю «Hi ESP»");
    return true;
}

bool running() { return s_running && !s_paused; }

void pause() {
    if (s_running && !s_paused) {
        sr_pause();
        s_paused = true;
    }
}

void resume() {
    if (s_running && s_paused) {
        sr_resume();
        sr_set_mode(SR_MODE_WAKEWORD);
        s_paused = false;
    }
}

void rearm() {
    if (s_running && !s_paused) {
        sr_set_mode(SR_MODE_WAKEWORD);
    }
}

}  // namespace wake_word
