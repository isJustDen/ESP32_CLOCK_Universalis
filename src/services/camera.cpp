// camera.cpp — описание модуля в camera.h

#include "camera.h"

#include <Arduino.h>
#include <Wire.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "core/state.h"
#include "drivers/i2c_bus.h"
#include "pins.h"

namespace camera {

static constexpr uint32_t IDLE_OFF_MS = 60000;  // без запросов 60 с — выключить
static constexpr int WARMUP_FRAMES = 4;         // первые кадры тёмные, пока подстраивается

static SemaphoreHandle_t s_mutex = nullptr;
static bool s_running = false;
static uint32_t s_lastUseMs = 0;

// Отвечает ли камера по известному адресу (см. «почему так» в camera.h).
static bool cameraAnswers() {
    for (uint8_t addr : {0x30, 0x3C}) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            return true;
        }
    }
    return false;
}

// Запуск камеры. Вызывается под мьютексом.
static Status powerUp() {
    // Замок шины на запуск: драйвер камеры пишет десятки регистров мимо Wire,
    // датчики и энкодер подождут (~0,3 с). Прогрев кадров — уже без замка.
    i2c_bus::lock();
    if (!cameraAnswers()) {
        i2c_bus::unlock();
        Serial.println("Камера: не отвечает по I2C (0x30/0x3C). Вставлена ли она?");
        return Status::NotFound;
    }
    camera_config_t c = {};
    c.pin_pwdn = pins::cam::PWDN;
    c.pin_reset = pins::cam::RESET;
    c.pin_xclk = pins::cam::XCLK;
    // -1: своей шины не создавать, взять открытую шину датчиков (Wire = порт 0).
    c.pin_sccb_sda = -1;
    c.pin_sccb_scl = -1;
    c.sccb_i2c_port = 0;
    c.pin_d0 = pins::cam::D0;
    c.pin_d1 = pins::cam::D1;
    c.pin_d2 = pins::cam::D2;
    c.pin_d3 = pins::cam::D3;
    c.pin_d4 = pins::cam::D4;
    c.pin_d5 = pins::cam::D5;
    c.pin_d6 = pins::cam::D6;
    c.pin_d7 = pins::cam::D7;
    c.pin_vsync = pins::cam::VSYNC;
    c.pin_href = pins::cam::HREF;
    c.pin_pclk = pins::cam::PCLK;
    c.xclk_freq_hz = 20000000;
    // Таймер и канал ШИМ для XCLK. Канал 7 (таймер 3) занят подсветкой дисплея.
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_SVGA;  // 800x600: читаемо в Telegram, кадр 30-80 КБ
    c.jpeg_quality = 12;            // 0..63, меньше = лучше и тяжелее
    c.fb_count = 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    c.grab_mode = CAMERA_GRAB_LATEST;  // всегда самый свежий кадр

    const esp_err_t err = esp_camera_init(&c);
    if (err != ESP_OK) {
        Serial.printf("Камера: не запустилась (ошибка 0x%x)\n", err);
        esp_camera_deinit();
        i2c_bus::unlock();
        return err == ESP_ERR_CAMERA_NOT_DETECTED ? Status::NotFound : Status::Error;
    }
    i2c_bus::unlock();
    // Пропускаем первые кадры: экспозиция и баланс белого ещё не подстроились.
    for (int i = 0; i < WARMUP_FRAMES; ++i) {
        camera_fb_t* fb = esp_camera_fb_get();
        if (fb != nullptr) {
            esp_camera_fb_return(fb);
        }
    }
    sensor_t* s = esp_camera_sensor_get();
    Serial.printf("Камера: запущена, датчик PID 0x%x\n", s != nullptr ? s->id.PID : 0);
    s_running = true;
    return Status::Ok;
}

// Выключение. Вызывается под мьютексом. Шину I2C драйвер не закрывает:
// она не его (sccb_i2c_port), датчики продолжают работать.
static void powerDown(const char* why) {
    if (!s_running) {
        return;
    }
    {
        i2c_bus::Guard bus;
        esp_camera_deinit();
    }
    s_running = false;
    Serial.printf("Камера: выключена (%s)\n", why);
}

camera_fb_t* acquire(Status& status) {
    if (!state::get().camSwitchOn) {
        status = Status::SwitchOff;
        return nullptr;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_running) {
        status = powerUp();
        if (status != Status::Ok) {
            xSemaphoreGive(s_mutex);
            return nullptr;
        }
    }
    camera_fb_t* fb = esp_camera_fb_get();
    if (fb == nullptr) {
        Serial.println("Камера: кадр не получен");
        status = Status::Error;
        xSemaphoreGive(s_mutex);
        return nullptr;
    }
    s_lastUseMs = millis();
    status = Status::Ok;
    return fb;  // мьютекс держим до release()
}

void release(camera_fb_t* fb) {
    if (fb != nullptr) {
        esp_camera_fb_return(fb);
        xSemaphoreGive(s_mutex);
    }
}

const char* statusText(Status s) {
    switch (s) {
        case Status::Ok: return "Камера работает";
        case Status::SwitchOff: return "Камера выключена: тумблер или Настройки → Камера и микрофон";
        case Status::NotFound: return "Камера не найдена: проверь шлейф";
        case Status::Error: return "Камера не дала кадр, попробуй ещё раз";
    }
    return "";
}

bool running() { return s_running; }

static void taskBody(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(300));
        if (!s_running) {
            continue;
        }
        const bool switchOff = !state::get().camSwitchOn;
        const bool idle = millis() - s_lastUseMs > IDLE_OFF_MS;
        if (switchOff || idle) {
            xSemaphoreTake(s_mutex, portMAX_DELAY);
            powerDown(switchOff ? "тумблер" : "нет запросов 60 с");
            xSemaphoreGive(s_mutex);
        }
    }
}

void start() {
    s_mutex = xSemaphoreCreateMutex();
    // Ядро 0, приоритет 1: только следит за тумблером.
    xTaskCreatePinnedToCore(taskBody, "camera", 3072, nullptr, 1, nullptr, 0);
}

}  // namespace camera
