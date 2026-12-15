// board_info.cpp — описание модуля в board_info.h

#include "board_info.h"

#include <Arduino.h>
#include <esp_chip_info.h>

namespace board_info {

// Размер тестового блока PSRAM: 1 МБ. Достаточно, чтобы заметить сбой,
// и мало, чтобы проверка шла доли секунды.
static constexpr size_t PSRAM_TEST_BYTES = 1024 * 1024;

void printReport() {
    esp_chip_info_t chip;
    esp_chip_info(&chip);  // функция ESP-IDF, доступна прямо из Arduino 3.x

    Serial.println("========== Плата ==========");
    Serial.printf("Чип:            %s, ревизия %d, ядер %d\n",
                  ESP.getChipModel(), ESP.getChipRevision(), chip.cores);
    Serial.printf("Частота CPU:    %lu МГц\n", (unsigned long)ESP.getCpuFreqMHz());
    Serial.printf("Ядро Arduino:   %s\n", ESP_ARDUINO_VERSION_STR);
    Serial.printf("ESP-IDF:        %s\n", esp_get_idf_version());

    // Флеш: ожидаем 16 МБ. Если 4 или 8 — не та настройка flash_size.
    Serial.printf("Flash:          %lu MB\n",
                  (unsigned long)(ESP.getFlashChipSize() / (1024 * 1024)));

    // Внутренняя память (SRAM) — в ней работают задачи и буферы DMA дисплея.
    Serial.printf("SRAM свободно:  %lu КБ\n", (unsigned long)(ESP.getFreeHeap() / 1024));

    // PSRAM: ожидаем 8 МБ.
    if (psramFound()) {
        Serial.printf("PSRAM:          %lu MB, свободно %lu КБ\n",
                      (unsigned long)(ESP.getPsramSize() / (1024 * 1024)),
                      (unsigned long)(ESP.getFreePsram() / 1024));
    } else {
        Serial.println("PSRAM:          НЕ НАЙДЕНА (проверь memory_type в platformio.ini)");
    }
}

bool testPsram() {
    if (!psramFound()) {
        return false;
    }

    // ps_malloc выделяет память именно в PSRAM, а не во внутренней SRAM.
    uint8_t* buf = static_cast<uint8_t*>(ps_malloc(PSRAM_TEST_BYTES));
    if (buf == nullptr) {
        Serial.println("PSRAM тест: не удалось выделить 1 МБ");
        return false;
    }

    // Пишем узор, зависящий от адреса: так ловятся и битые ячейки,
    // и перепутанные линии адреса (простой узор вроде 0xFF их не заметит).
    for (size_t i = 0; i < PSRAM_TEST_BYTES; i++) {
        buf[i] = static_cast<uint8_t>((i * 31u) ^ (i >> 8));
    }

    size_t errors = 0;
    for (size_t i = 0; i < PSRAM_TEST_BYTES; i++) {
        if (buf[i] != static_cast<uint8_t>((i * 31u) ^ (i >> 8))) {
            errors++;
        }
    }

    free(buf);  // память, выделенную ps_malloc, освобождаем обычным free

    if (errors == 0) {
        Serial.println("PSRAM тест:     OK (1 МБ записан и прочитан)");
        return true;
    }
    Serial.printf("PSRAM тест:     ОШИБКИ в %u байтах из %u\n",
                  (unsigned)errors, (unsigned)PSRAM_TEST_BYTES);
    return false;
}

}  // namespace board_info
