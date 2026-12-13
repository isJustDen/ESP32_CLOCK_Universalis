// cam_stream.cpp — описание модуля в cam_stream.h

#include "cam_stream.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>

#include "core/settings.h"
#include "core/state.h"
#include "services/camera.h"
#include "telegram_data.h"

namespace cam_stream {

static WebServer s_server(PORT);

static constexpr uint32_t STREAM_MAX_MS = 30UL * 60UL * 1000UL;  // одно видео не дольше 30 мин
static constexpr uint32_t FRAME_PAUSE_MS = 80;                    // ~10 кадров/с, хватает и не душит Wi-Fi

bool isLocalAddress(const IPAddress& ip) { return telegram_data::isLocalIPv4(ip[0], ip[1]); }

// Проверки перед любым ответом. false — ответ уже отправлен.
static bool allowed() {
    const IPAddress ip = s_server.client().remoteIP();
    if (!isLocalAddress(ip)) {
        Serial.printf("Камера: отказ чужому адресу %s\n", ip.toString().c_str());
        s_server.send(403, "text/plain; charset=utf-8", "Камера доступна только из домашней сети или VPN");
        return false;
    }
    if (!state::get().camSwitchOn) {
        s_server.send(403, "text/plain; charset=utf-8", camera::statusText(camera::Status::SwitchOff));
        return false;
    }
    const String pass = settings::get().webPass;
    if (pass.length() == 0) {
        s_server.send(403, "text/plain; charset=utf-8",
                      "Задай пароль страницы: set webpass твой_пароль");
        return false;
    }
    if (!s_server.authenticate("admin", pass.c_str())) {
        s_server.requestAuthentication(BASIC_AUTH, "AegisDesk");
        return false;
    }
    return true;
}

static void handlePage() {
    if (!allowed()) return;
    s_server.send(200, "text/html; charset=utf-8",
                  F("<!DOCTYPE html><html lang='ru'><head><meta charset='utf-8'>"
                    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                    "<title>Камера</title><style>body{background:#111;color:#eee;"
                    "font-family:system-ui,sans-serif;margin:0;padding:12px}"
                    "img{width:100%;max-width:800px;display:block}a{color:#9cf}</style>"
                    "</head><body><img src='/stream' alt='Видео'>"
                    "<p><a href='/photo.jpg'>Снимок</a></p></body></html>"));
}

static void handlePhoto() {
    if (!allowed()) return;
    camera::Status st;
    camera_fb_t* fb = camera::acquire(st);
    if (fb == nullptr) {
        s_server.send(503, "text/plain; charset=utf-8", camera::statusText(st));
        return;
    }
    s_server.setContentLength(fb->len);
    s_server.send(200, "image/jpeg", "");
    s_server.client().write(fb->buf, fb->len);
    camera::release(fb);
}

// MJPEG: кадры JPEG один за другим через границу «frame». Браузер
// показывает это в <img> как видео.
static void handleStream() {
    if (!allowed()) return;
    NetworkClient client = s_server.client();
    client.print(F("HTTP/1.1 200 OK\r\n"
                   "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
                   "Cache-Control: no-store\r\n"
                   "Connection: close\r\n\r\n"));
    Serial.printf("Камера: видео для %s\n", client.remoteIP().toString().c_str());
    const uint32_t startMs = millis();
    char head[96];
    while (client.connected() && millis() - startMs < STREAM_MAX_MS) {
        camera::Status st;
        camera_fb_t* fb = camera::acquire(st);  // тумблер выключили — вернёт nullptr
        if (fb == nullptr) {
            break;
        }
        const int n = snprintf(head, sizeof(head),
                               "--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n",
                               (unsigned)fb->len);
        const bool ok = client.write(reinterpret_cast<uint8_t*>(head), n) == (size_t)n &&
                        client.write(fb->buf, fb->len) == fb->len &&
                        client.write(reinterpret_cast<const uint8_t*>("\r\n"), 2) == 2;
        camera::release(fb);
        if (!ok) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(FRAME_PAUSE_MS));
    }
    client.stop();
    Serial.println("Камера: видео закончено");
}

static void taskBody(void*) {
    s_server.on("/", HTTP_GET, handlePage);
    s_server.on("/photo.jpg", HTTP_GET, handlePhoto);
    s_server.on("/stream", HTTP_GET, handleStream);
    s_server.onNotFound([] { s_server.send(404, "text/plain", "404"); });

    bool started = false;
    for (;;) {
        // Только в домашней сети: в режиме первой настройки (точка доступа) камера не нужна.
        if (!started && WiFi.status() == WL_CONNECTED) {
            s_server.begin();
            started = true;
            Serial.printf("Камера: http://aegisdesk.local:%u (только своя сеть и VPN)\n", PORT);
        }
        if (started) {
            s_server.handleClient();
        }
        vTaskDelay(pdMS_TO_TICKS(started ? 10 : 1000));
    }
}

void start() {
    // Ядро 0, приоритет 1. Стек 6 КБ: кадр не копируется, пишется из буфера камеры.
    xTaskCreatePinnedToCore(taskBody, "camstream", 6144, nullptr, 1, nullptr, 0);
}

}  // namespace cam_stream
