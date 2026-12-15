// crash_report.cpp — описание модуля в crash_report.h

#include "crash_report.h"

#include <Arduino.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include "core/alerts.h"
#include "core/i18n.h"

namespace crash_report {

// Сбой или нет, и как назвать по-человечески. nullptr — обычный старт.
static const char* failureName(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_PANIC: return i18n::t("ошибка в программе", "program error");
        case ESP_RST_INT_WDT: return i18n::t("зависание (сторож прерываний)", "hang (interrupt watchdog)");
        case ESP_RST_TASK_WDT: return i18n::t("зависание задачи (сторож задач)", "task hang (task watchdog)");
        case ESP_RST_WDT: return i18n::t("сторожевой таймер", "watchdog");
        case ESP_RST_BROWNOUT: return i18n::t("просадка питания", "brownout");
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
        alerts::post(i18n::t("⚠️ Часы перезагрузились после сбоя: %s. Задача «%s», адрес 0x%08lx.",
                             "⚠️ The clock restarted after a crash: %s. Task \"%s\", address 0x%08lx."),
                     why, sum.exc_task, (unsigned long)sum.exc_pc);
        esp_core_dump_image_erase();  // одно падение — одно сообщение
    } else {
        alerts::post(i18n::t("⚠️ Часы перезагрузились после сбоя: %s.", "⚠️ The clock restarted after a crash: %s."), why);
    }
}

}  // namespace crash_report
