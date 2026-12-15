// state.cpp — описание модуля в state.h

#include "state.h"

#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace state {

static Snapshot current;
static SemaphoreHandle_t mutex = nullptr;

void begin() {
    if (mutex == nullptr) {
        mutex = xSemaphoreCreateMutex();
    }
}

void lock() {
    xSemaphoreTake(mutex, portMAX_DELAY);
}

void unlock() {
    xSemaphoreGive(mutex);
}

Snapshot& unsafeRef() {
    return current;
}

Snapshot get() {
    lock();
    Snapshot copy = current;
    unlock();
    return copy;
}

}  // namespace state
