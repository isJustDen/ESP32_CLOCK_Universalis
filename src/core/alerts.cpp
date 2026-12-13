// alerts.cpp — описание модуля в alerts.h

#include "alerts.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace alerts {

static constexpr UBaseType_t QUEUE_LEN = 16;

struct Item {
    char text[MAX_TEXT];
};

static QueueHandle_t s_queue = nullptr;

void begin() {
    if (s_queue == nullptr) {
        // 16 x 200 байт = 3,2 КБ. Элемент копируется в очередь целиком.
        s_queue = xQueueCreate(QUEUE_LEN, sizeof(Item));
    }
}

void post(const char* fmt, ...) {
    Item item;
    va_list args;
    va_start(args, fmt);
    vsnprintf(item.text, sizeof(item.text), fmt, args);
    va_end(args);

    Serial.printf("ТРЕВОГА/СОБЫТИЕ: %s\n", item.text);
    if (s_queue == nullptr || xQueueSend(s_queue, &item, 0) != pdTRUE) {
        Serial.println("  (очередь сообщений полна, в Telegram не уйдёт)");
    }
}

bool take(char* out, size_t outSize, unsigned waitMs) {
    Item item;
    if (s_queue == nullptr || xQueueReceive(s_queue, &item, pdMS_TO_TICKS(waitMs)) != pdTRUE) {
        return false;
    }
    strncpy(out, item.text, outSize - 1);
    out[outSize - 1] = '\0';
    return true;
}

}  // namespace alerts
