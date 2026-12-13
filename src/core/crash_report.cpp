// crash_report.cpp — описание модуля в crash_report.h

#include "crash_report.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include "core/alerts.h"

namespace crash_report {

// Сбой или нет, и как назвать по-человечески. nullptr — обычный старт.
static const char* failureName(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_PANIC: return "ошибка в программе";
        case ESP_RST_INT_WDT: return "зависание (сторож прерываний)";
        case ESP_RST_TASK_WDT: return "зависание задачи (сторож задач)";
        case ESP_RST_WDT: return "сторожевой таймер";
        case ESP_RST_BROWNOUT: return "просадка питания";
        default: return nullptr;
    }
}

void check() {
    const esp_reset_reason_t r = esp_reset_reason();
    const char* why = failureName(r);
    if (why == nullptr) {
        return;
    }
    esp_core_dump_summary_t sum = {};
    if (esp_core_dump_image_check() == ESP_OK && esp_core_dump_get_summary(&sum) == ESP_OK) {
        sum.exc_task[sizeof(sum.exc_task) - 1] = '\0';
        alerts::post("⚠️ Часы перезагрузились после сбоя: %s. Задача «%s», адрес 0x%08lx.",
                     why, sum.exc_task, (unsigned long)sum.exc_pc);
        esp_core_dump_image_erase();  // одно падение — одно сообщение
    } else {
        alerts::post("⚠️ Часы перезагрузились после сбоя: %s.", why);
    }
}

}  // namespace crash_report
