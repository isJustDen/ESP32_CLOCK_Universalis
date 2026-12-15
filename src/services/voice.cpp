// voice.cpp — описание модуля в voice.h

#include "voice.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "services/audio.h"
#include "services/net_task.h"

namespace voice {

struct Job {
    uint8_t* wav;
    size_t size;
};

static QueueHandle_t s_queue = nullptr;

bool configured() {
    return settings::get().voice.length() > 0;
}

bool submit(uint8_t* wav, size_t size) {
    if (s_queue == nullptr) {
        return false;
    }
    const Job job{wav, size};
    return xQueueSend(s_queue, &job, 0) == pdTRUE;
}

static void showReply(const char* heard, const char* reply) {
    state::modify([&](state::Snapshot& s) {
        snprintf(s.voiceHeard, sizeof(s.voiceHeard), "%s", heard);
        snprintf(s.voiceReply, sizeof(s.voiceReply), "%s", reply);
    });
}

// Адрес сервера без «/» в конце.
static String baseUrl() {
    String base = settings::get().voice;
    base.trim();
    while (base.endsWith("/")) {
        base.remove(base.length() - 1);
    }
    return base;
}

static void runAction(const char* action, int value) {
    if (action == nullptr || action[0] == '\0') {
        return;
    }
    Serial.printf("Голос: команда %s %d\n", action, value);
    if (strcmp(action, "radio_on") == 0) {
        audio::radioPlay(value > 0 ? value - 1 : -1);  // сервер считает станции с 1
    } else if (strcmp(action, "radio_off") == 0) {
        audio::radioStop();
    } else if (strcmp(action, "radio_next") == 0) {
        audio::radioNext(value < 0 ? -1 : 1);
    } else if (strcmp(action, "volume") == 0) {
        audio::setVolume(value);
    } else if (strcmp(action, "refresh") == 0) {
        net_task::requestRefresh();
    }
}

// Отправить запись, разобрать ответ. Всегда заканчивается вызовом
// audio::playAnswer или audio::answerDone.
static void process(const Job& job) {
    const settings::Config cfg = settings::get();
    const String base = baseUrl();
    if (base.length() == 0 || WiFi.status() != WL_CONNECTED) {
        showReply("", base.length() == 0 ? "Сервер голоса не задан" : "Нет Wi-Fi");
        audio::answerDone();
        return;
    }

    NetworkClient client;
    HTTPClient http;
    http.setConnectTimeout(3000);
    http.setTimeout(30000);  // распознавание + ответ + синтез на ноутбуке
    if (!http.begin(client, base + "/api/voice")) {
        showReply("", "Неверный адрес сервера голоса");
        audio::answerDone();
        return;
    }
    http.addHeader("Content-Type", "audio/wav");
    if (cfg.voiceKey.length() > 0) {
        http.addHeader("X-Key", cfg.voiceKey);
    }
    // Язык экрана = язык вопроса: сервер распознаёт и отвечает на нём.
    http.addHeader("X-Lang", i18n::en() ? "en" : "ru");
    const uint32_t t0 = millis();
    const int code = http.POST(job.wav, job.size);
    if (code != HTTP_CODE_OK) {
        Serial.printf("Голос: сервер ответил %d (%s)\n", code,
                      code < 0 ? http.errorToString(code).c_str() : "");
        showReply("", code < 0 ? "Сервер голоса недоступен"
                      : code == 401 ? "Сервер голоса: неверный ключ (vkey)"
                                    : "Ошибка сервера голоса");
        http.end();
        audio::answerDone();
        return;
    }
    const String body = http.getString();
    http.end();

    JsonDocument doc;
    if (deserializeJson(doc, body) != DeserializationError::Ok) {
        showReply("", "Сервер голоса прислал непонятный ответ");
        audio::answerDone();
        return;
    }
    const char* heard = doc["heard"] | "";
    const char* reply = doc["reply"] | "";
    const char* sound = doc["audio"] | "";
    const char* action = doc["action"] | "";
    const int value = doc["value"] | 0;
    Serial.printf("Голос: за %lu мс. Услышал «%s», ответ «%s»\n",
                  (unsigned long)(millis() - t0), heard, reply);
    showReply(heard, reply);
    runAction(action, value);

    if (sound[0] != '\0') {
        // Относительный адрес — на том же сервере.
        const String url = strncmp(sound, "http", 4) == 0 ? String(sound) : base + sound;
        audio::playAnswer(url.c_str());
    } else {
        audio::answerDone();
    }
}

static void taskBody(void*) {
    Job job;
    for (;;) {
        if (xQueueReceive(s_queue, &job, portMAX_DELAY) == pdTRUE) {
            process(job);
            heap_caps_free(job.wav);
        }
    }
}

void start() {
    s_queue = xQueueCreate(1, sizeof(Job));
    // Ядро 0, приоритет 1: ждёт сеть, никого не торопит.
    xTaskCreatePinnedToCore(taskBody, "voice", 8192, nullptr, 1, nullptr, 0);
}

}  // namespace voice
