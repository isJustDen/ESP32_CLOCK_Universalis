// alerts.cpp — описание модуля в alerts.h

#include "alerts.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "telegram_data.h"

namespace alerts {

static constexpr UBaseType_t QUEUE_LEN = 16;

struct Item {
    char text[MAX_TEXT];
    bool urgent;
};

static QueueHandle_t s_queue = nullptr;

void begin() {
    if (s_queue == nullptr) {
        // 16 x 400 байт = 6,4 КБ. Элемент копируется в очередь целиком.
        s_queue = xQueueCreate(QUEUE_LEN, sizeof(Item));
    }
}

static void push(bool urgent, const char* fmt, va_list args) {
    Item item;
    item.urgent = urgent;
    vsnprintf(item.text, sizeof(item.text), fmt, args);
    telegram_data::trimUtf8(item.text);  // обрезка не должна оставить половину буквы

    Serial.printf("ТРЕВОГА/СОБЫТИЕ: %s\n", item.text);
    if (s_queue == nullptr || xQueueSend(s_queue, &item, 0) != pdTRUE) {
        Serial.println("  (очередь сообщений полна, в Telegram не уйдёт)");
    }
}

void post(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    push(true, fmt, args);
    va_end(args);
}

void info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    push(false, fmt, args);
    va_end(args);
}

bool take(char* out, size_t outSize, unsigned waitMs, bool& urgent) {
    Item item;
    if (s_queue == nullptr || xQueueReceive(s_queue, &item, pdMS_TO_TICKS(waitMs)) != pdTRUE) {
        return false;
    }
    strncpy(out, item.text, outSize - 1);
    out[outSize - 1] = '\0';
    urgent = item.urgent;
    return true;
}

}  // namespace alerts
