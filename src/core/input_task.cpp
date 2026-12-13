// input_task.cpp — описание модуля в input_task.h

#include "input_task.h"

#include <Arduino.h>

#include "core/settings.h"
#include "core/state.h"
#include "drivers/pcf8574.h"
#include "encoder.h"
#include "pins.h"

namespace input_task {

namespace ex = pins::expander;

static constexpr uint32_t POLL_MS = 2;
static constexpr uint32_t RETRY_MS = 2000;  // повторный поиск PCF8574

// Бит = 0 — контакт замкнут на GND (см. drivers/pcf8574.h).
static bool closed(uint8_t pins, uint8_t bit) {
    return (pins & (1u << bit)) == 0;
}

// Нет PCF8574 (тумблеры не куплены или не подключены): камера и микрофон
// берутся из настроек cam и mic — их меняют переключатели на экране
// (Настройки → Камера и микрофон), в вебе или set cam 1.
// Тумблеры, когда они есть, главнее: это «железная» приватность.
static void applySoftSwitches() {
    // Читаем настройки, только если они менялись (копия Config — ~30 строк).
    static uint32_t seenVersion = 0;
    static bool first = true;
    const uint32_t v = settings::version();
    if (!first && v == seenVersion) return;
    first = false;
    seenVersion = v;
    const settings::Config cfg = settings::get();
    const bool cam = cfg.cam == "1";
    const bool mic = cfg.mic != "0";
    const state::Snapshot s = state::get();
    if (s.camSwitchOn == cam && s.micSwitchOn == mic) return;
    state::modify([&](state::Snapshot& st) {
        st.camSwitchOn = cam;
        st.micSwitchOn = mic;
    });
    Serial.printf("Экран: камера %s, микрофон %s\n", cam ? "вкл" : "выкл", mic ? "вкл" : "выкл");
}

static void taskBody(void*) {
    encoder::Decoder decoder;
    encoder::Button button;
    encoder::Switch camSwitch;
    encoder::Switch micSwitch;
    bool lastPressed = false;

    bool present = pcf8574::begin();
    uint32_t lastTryMs = millis();
    uint32_t lastSoftMs = 0;
    state::modify([&](state::Snapshot& s) { s.hasExpander = present; });

    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(POLL_MS));
        const uint32_t now = millis();

        if (!present) {
            if (now - lastSoftMs >= 300) {
                lastSoftMs = now;
                applySoftSwitches();
            }
            if (now - lastTryMs >= RETRY_MS) {
                lastTryMs = now;
                present = pcf8574::begin();
                if (present) {
                    state::modify([&](state::Snapshot& s) { s.hasExpander = true; });
                }
            }
            continue;
        }

        uint8_t pins = 0xFF;
        if (!pcf8574::read(pins)) {
            Serial.println("PCF8574: перестал отвечать");
            present = false;
            lastTryMs = now;
            state::modify([&](state::Snapshot& s) { s.hasExpander = false; });
            continue;
        }

        const int step = decoder.update(closed(pins, ex::ENC_A), closed(pins, ex::ENC_B));
        const encoder::Button::Event btn = button.update(now, closed(pins, ex::ENC_SW));
        // Тумблер «включён» = контакт замкнут. Если на твоём тумблере
        // наоборот — поменяй здесь closed(...) на !closed(...).
        const bool camChanged = camSwitch.update(now, closed(pins, ex::SW_CAM));
        const bool micChanged = micSwitch.update(now, closed(pins, ex::SW_MIC));
        const bool pressedChanged = button.pressed() != lastPressed;
        lastPressed = button.pressed();

        // Ничего не произошло — состояние не трогаем (500 раз в секунду
        // брать мьютекс впустую незачем).
        if (step == 0 && btn == encoder::Button::Event::None && !camChanged && !micChanged &&
            !pressedChanged) {
            continue;
        }

        if (camChanged) {
            // LED_CAM_N: 0 = горит.
            pcf8574::setOutput(ex::LED_CAM_N, !camSwitch.on());
            Serial.printf("Тумблер камеры: %s\n", camSwitch.on() ? "вкл" : "выкл");
        }
        if (micChanged) {
            Serial.printf("Тумблер микрофона: %s\n", micSwitch.on() ? "вкл" : "выкл");
        }

        int32_t count = 0;
        state::modify([&](state::Snapshot& s) {
            s.encoderCount += step;
            s.encoderPressed = button.pressed();
            if (btn == encoder::Button::Event::Click) s.clicks++;
            if (btn == encoder::Button::Event::LongPress) s.longPresses++;
            s.camSwitchOn = camSwitch.on();
            s.micSwitchOn = micSwitch.on();
            count = s.encoderCount;
        });

        if (step != 0) {
            Serial.printf("Энкодер: %ld\n", (long)count);
        }
        if (btn == encoder::Button::Event::Click) {
            Serial.println("Энкодер: нажатие");
        } else if (btn == encoder::Button::Event::LongPress) {
            Serial.println("Энкодер: долгое нажатие");
        }
    }
}

void start() {
    // Ядро 0, приоритет 4 — выше задачи датчиков (3).
    xTaskCreatePinnedToCore(taskBody, "input", 4096, nullptr, 4, nullptr, 0);
}

}  // namespace input_task
