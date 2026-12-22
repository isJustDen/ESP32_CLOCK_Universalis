// cam_stream.cpp — описание модуля в cam_stream.h

#include "cam_stream.h"

#include <Arduino.h>
#include <WiFi.h>
#include <base64.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "core/settings.h"
#include "core/state.h"
#include "http_head.h"
#include "login_guard.h"
#include "services/camera.h"
#include "services/web_auth.h"
#include "telegram_data.h"

namespace cam_stream {

static NetworkServer s_server(PORT);
// Соединение -> задача видео. passVersion — какой пароль был при входе.
struct StreamJob {
    NetworkClient* client;
    uint32_t passVersion;
};
static QueueHandle_t s_streamQueue = nullptr;
static volatile bool s_streamBusy = false;

static constexpr uint32_t STREAM_MAX_MS = 30UL * 60UL * 1000UL;  // одно видео не дольше 30 мин
static constexpr uint32_t FRAME_PAUSE_MS = 80;                    // ~10 кадров/с, хватает и не душит Wi-Fi
static constexpr uint32_t HEADER_TIMEOUT_MS = 3000;

bool isLocalAddress(const IPAddress& ip) { return telegram_data::isLocalIPv4(ip[0], ip[1]); }

static void reply(NetworkClient& c, int code, const char* status, const char* type,
                  const String& body, const char* extraHeader = nullptr) {
    c.printf("HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n"
             "Cache-Control: no-store\r\nConnection: close\r\n",
             code, status, type, (unsigned)body.length());
    if (extraHeader != nullptr) c.print(extraHeader);
    c.print("\r\n");
    c.print(body);
}

static void replyText(NetworkClient& c, int code, const char* status, const char* text) {
    reply(c, code, status, "text/plain; charset=utf-8", String(text));
}

// Читает запрос по байту в буферы фиксированного размера (lib/aegis_logic/
// http_head). HEADER_TIMEOUT_MS — на весь запрос, а не на строку: сервер
// однопоточный, и клиент, который шлёт по строке раз в 2 с, занимал бы его
// до двух минут (пачка 22.12, A6). false — ответа не будет или он уже ушёл.
static bool readRequest(NetworkClient& c, http_head::Parser& req) {
    using St = http_head::Parser::State;
    const uint32_t startMs = millis();
    while (req.state() == St::Reading) {
        if (millis() - startMs >= HEADER_TIMEOUT_MS) return false;
        if (c.available() > 0) {
            const int ch = c.read();
            if (ch >= 0) req.feed(static_cast<char>(ch));
        } else if (!c.connected()) {
            return false;
        } else {
            vTaskDelay(pdMS_TO_TICKS(5));
        }
    }
    if (req.state() == St::TooLarge) {
        replyText(c, 431, "Request Header Fields Too Large", "431");
    }
    return req.state() == St::Done;
}

// Проверки перед любым ответом (адрес уже проверен в handle). false — ответ
// уже отправлен.
static bool allowed(NetworkClient& c, const char* auth) {
    if (!state::get().camSwitchOn) {
        replyText(c, 403, "Forbidden", camera::statusText(camera::Status::SwitchOff));
        return false;
    }
    const String pass = settings::get().webPass;
    if (pass.length() == 0) {
        replyText(c, 403, "Forbidden", "Задай пароль страницы: set webpass твой_пароль");
        return false;
    }
    // Общая с веб-страницей защита от перебора пароля, отдельно по адресам.
    const uint32_t ip = static_cast<uint32_t>(c.remoteIP());
    if (web_auth::lockedSeconds(ip) > 0) {
        replyText(c, 429, "Too Many Requests", "Слишком много неверных паролей. Подожди минуту.");
        return false;
    }
    // Basic: «Basic base64(admin:пароль)».
    const String want = "Basic " + base64::encode("admin:" + pass);
    const bool ok = login_guard::sameSecret(want.c_str(), auth);
    if (ok || auth[0] != '\0') web_auth::report(ip, ok);  // без заголовка — не попытка
    if (!ok) {
        reply(c, 401, "Unauthorized", "text/plain; charset=utf-8", String("Нужен пароль"),
              "WWW-Authenticate: Basic realm=\"AegisDesk\"\r\n");
        return false;
    }
    return true;
}

static void sendPage(NetworkClient& c) {
    reply(c, 200, "OK", "text/html; charset=utf-8",
          String(F("<!DOCTYPE html><html lang='ru'><head><meta charset='utf-8'>"
                   "<meta name='viewport' content='width=device-width,initial-scale=1'>"
                   "<title>Камера</title><style>body{background:#111;color:#eee;"
                   "font-family:system-ui,sans-serif;margin:0;padding:12px}"
                   "img{width:100%;max-width:800px;display:block}a{color:#9cf}</style>"
                   "</head><body><img src='/stream' alt='Видео уже кто-то смотрит — "
                   "открой снимок'><p><a href='/photo.jpg'>Снимок</a></p></body></html>")));
}

static void sendPhoto(NetworkClient& c) {
    camera::Status st;
    camera_fb_t* fb = camera::acquire(st);  // идущее видео отпускает камеру между кадрами
    if (fb == nullptr) {
        replyText(c, 503, "Service Unavailable", camera::statusText(st));
        return;
    }
    c.printf("HTTP/1.1 200 OK\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n"
             "Cache-Control: no-store\r\nConnection: close\r\n\r\n",
             (unsigned)fb->len);
    c.write(fb->buf, fb->len);
    camera::release(fb);
}

// MJPEG: кадры JPEG один за другим через границу «frame». Браузер
// показывает это в <img> как видео.
static void streamTask(void*) {
    for (;;) {
        StreamJob job{};
        xQueueReceive(s_streamQueue, &job, portMAX_DELAY);
        NetworkClient& client = *job.client;
        client.print(F("HTTP/1.1 200 OK\r\n"
                       "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
                       "Cache-Control: no-store\r\n"
                       "Connection: close\r\n\r\n"));
        Serial.printf("Камера: видео для %s\n", client.remoteIP().toString().c_str());
        const uint32_t startMs = millis();
        uint32_t lastCheckMs = startMs;
        char head[96];
        while (client.connected() && millis() - startMs < STREAM_MAX_MS) {
            // Пароль сменили — тот, кто вошёл со старым, смотреть больше не должен.
            if (millis() - lastCheckMs >= 1000) {
                lastCheckMs = millis();
                if (settings::webPassVersion() != job.passVersion) {
                    Serial.println("Камера: пароль сменили, видео закрываю");
                    break;
                }
            }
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
        delete job.client;
        s_streamBusy = false;
        Serial.println("Камера: видео закончено");
    }
}

static void handle(NetworkClient& c) {
    // Чужой адрес — закрываем сразу, не читая: он не должен занимать сервер.
    const IPAddress ip = c.remoteIP();
    if (!isLocalAddress(ip)) {
        Serial.printf("Камера: отказ чужому адресу %s\n", ip.toString().c_str());
        c.stop();
        return;
    }
    http_head::Parser req;
    // Версию пароля берём до проверки: если его сменят в эту секунду, видео закроется.
    const uint32_t passVersion = settings::webPassVersion();
    if (!readRequest(c, req) || !allowed(c, req.auth())) {
        c.stop();
        return;
    }
    const String path = req.path();
    if (path == "/") {
        sendPage(c);
    } else if (path == "/photo.jpg") {
        sendPhoto(c);
    } else if (path == "/stream") {
        if (s_streamBusy) {
            replyText(c, 503, "Service Unavailable",
                      "Видео уже кто-то смотрит. Снимок: /photo.jpg");
        } else {
            // Соединение переходит задаче видео; здесь его не закрываем.
            s_streamBusy = true;
            const StreamJob job{new NetworkClient(c), passVersion};
            if (xQueueSend(s_streamQueue, &job, 0) != pdTRUE) {
                delete job.client;
                s_streamBusy = false;
            }
            return;
        }
    } else {
        replyText(c, 404, "Not Found", "404");
    }
    c.stop();
}

static void taskBody(void*) {
    bool started = false;
    for (;;) {
        // Только в домашней сети: в режиме первой настройки (точка доступа) камера не нужна.
        if (!started && WiFi.status() == WL_CONNECTED) {
            s_server.begin();
            started = true;
            Serial.printf("Камера: http://aegisdesk.local:%u (только своя сеть и VPN)\n", PORT);
        }
        if (started) {
            NetworkClient c = s_server.accept();
            if (c) {
                handle(c);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(started ? 10 : 1000));
    }
}

void start() {
    s_streamQueue = xQueueCreate(1, sizeof(StreamJob));
    // Обе задачи: ядро 0, приоритет 1. Стек 6 КБ: кадр не копируется,
    // пишется прямо из буфера камеры.
    xTaskCreatePinnedToCore(taskBody, "camhttp", 6144, nullptr, 1, nullptr, 0);
    xTaskCreatePinnedToCore(streamTask, "camstream", 6144, nullptr, 1, nullptr, 0);
}

}  // namespace cam_stream
