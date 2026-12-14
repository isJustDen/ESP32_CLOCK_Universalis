// history_log.cpp — описание модуля в history_log.h

#include "history_log.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <WebServer.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <math.h>
#include <time.h>

#include "core/state.h"
#include "history.h"

namespace history_log {

static constexpr time_t MIN_VALID_TIME = 1735689600;  // 2025 год: раньше — время не выставлено
static constexpr uint32_t SAMPLE_MS = 10000;
static constexpr uint32_t SAVE_MS = 30UL * 60UL * 1000UL;
static const char* FILE_NAME = "/history.bin";

static history::Ring* s_ring = nullptr;
static SemaphoreHandle_t s_mutex = nullptr;
static bool s_fsOk = false;

static void load() {
    File f = LittleFS.open(FILE_NAME, "r");
    if (!f) {
        Serial.println("История: файла нет, начинаю заново");
        return;
    }
    history::FileHeader h = {};
    const size_t fileSize = f.size();
    const size_t n = f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h)
                         ? history::pointsInFile(h, fileSize, history::CAPACITY)
                         : 0;
    for (size_t i = 0; i < n; ++i) {
        history::Point p;
        if (f.read(reinterpret_cast<uint8_t*>(&p), sizeof(p)) != sizeof(p)) break;
        s_ring->push(p);
    }
    f.close();
    Serial.printf("История: загружено %u точек\n", (unsigned)s_ring->size());
}

// Пишем во временный файл и переименовываем: если питание пропадёт
// посреди записи, старый файл останется целым.
static void save() {
    if (!s_fsOk) return;
    File f = LittleFS.open("/history.tmp", "w");
    if (!f) return;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const history::FileHeader h = {history::FILE_MAGIC, static_cast<uint32_t>(s_ring->size())};
    bool ok = f.write(reinterpret_cast<const uint8_t*>(&h), sizeof(h)) == sizeof(h);
    for (size_t i = 0; ok && i < s_ring->size(); ++i) {
        ok = f.write(reinterpret_cast<const uint8_t*>(&s_ring->at(i)), sizeof(history::Point)) ==
             sizeof(history::Point);
    }
    xSemaphoreGive(s_mutex);
    f.close();
    if (ok) {
        LittleFS.remove(FILE_NAME);
        LittleFS.rename("/history.tmp", FILE_NAME);
    } else {
        Serial.println("История: не удалось сохранить (место во флеш?)");
    }
}

static void taskBody(void*) {
    history::Averager avg;
    uint32_t lastSaveMs = millis();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
        const time_t now = time(nullptr);
        if (now < MIN_VALID_TIME) {
            continue;  // время ещё не известно
        }
        const state::Snapshot s = state::get();
        float v[history::METRIC_COUNT];
        v[history::Co2] = s.air.co2Ppm;
        v[history::Pm25] = s.air.pm25;
        v[history::Temp] = s.air.temperatureC;
        v[history::Humidity] = s.air.humidityPct;
        v[history::Voc] = s.air.vocIndex;
        v[history::Rad] = s.radStatic;
        if (avg.add(static_cast<uint32_t>(now), v)) {
            history::Point p;
            if (avg.take(p)) {
                xSemaphoreTake(s_mutex, portMAX_DELAY);
                s_ring->push(p);
                xSemaphoreGive(s_mutex);
            }
        }
        if (millis() - lastSaveMs >= SAVE_MS) {
            lastSaveMs = millis();
            save();
        }
    }
}

void start() {
    void* mem = heap_caps_malloc(history::CAPACITY * sizeof(history::Point), MALLOC_CAP_SPIRAM);
    s_mutex = xSemaphoreCreateMutex();
    if (mem == nullptr || s_mutex == nullptr) {
        Serial.println("История: нет памяти");
        return;
    }
    s_ring = new history::Ring(static_cast<history::Point*>(mem), history::CAPACITY);
    // true — отформатировать раздел, если он пустой или от старой таблицы разделов.
    s_fsOk = LittleFS.begin(true);
    if (s_fsOk) {
        load();
    } else {
        Serial.println("История: LittleFS не запустилась, храню только до перезагрузки");
    }
    // Ядро 0, приоритет 1: работа раз в 10 с.
    xTaskCreatePinnedToCore(taskBody, "history", 4096, nullptr, 1, nullptr, 0);
}

size_t size() { return s_ring != nullptr ? s_ring->size() : 0; }

size_t series(history::Metric metric, uint32_t hours, float* out, size_t count) {
    static constexpr size_t MAX_COUNT = 200;
    if (count > MAX_COUNT) count = MAX_COUNT;
    float sum[MAX_COUNT] = {};
    uint16_t num[MAX_COUNT] = {};
    for (size_t i = 0; i < count; ++i) out[i] = NAN;
    if (s_ring == nullptr || count == 0 || hours == 0) return 0;

    const uint32_t now = static_cast<uint32_t>(time(nullptr));
    const uint32_t span = hours * 3600;
    const uint32_t from = now - span;
    // Кольцо — 2016 точек в PSRAM: пройти его целиком быстро (доли мс).
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (size_t i = 0; i < s_ring->size(); ++i) {
        const history::Point& p = s_ring->at(i);
        if (p.time < from || p.time > now) continue;
        const int16_t v = p.value[metric];
        if (v == history::NONE) continue;
        const size_t idx = static_cast<size_t>(static_cast<uint64_t>(p.time - from) * count / span);
        if (idx >= count) continue;
        sum[idx] += history::decode(v, metric);
        ++num[idx];
    }
    xSemaphoreGive(s_mutex);

    size_t filled = 0;
    for (size_t i = 0; i < count; ++i) {
        if (num[i] > 0) {
            out[i] = sum[i] / num[i];
            ++filled;
        }
    }
    return filled;
}

// Копия точек за последние hours часов (в PSRAM, освободить heap_caps_free).
// Копируем под мьютексом, чтобы не держать его, пока данные медленно уходят
// по Wi-Fi. n = 0 — точек нет (указатель всё равно надо освободить).
static history::Point* copyWindow(uint32_t hours, size_t& n) {
    n = 0;
    if (s_ring == nullptr) return nullptr;
    const uint32_t now = static_cast<uint32_t>(time(nullptr));
    const uint32_t from = now - hours * 3600;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    size_t first = 0;
    while (first < s_ring->size() && s_ring->at(first).time < from) ++first;
    n = s_ring->size() - first;
    history::Point* pts =
        static_cast<history::Point*>(heap_caps_malloc((n ? n : 1) * sizeof(history::Point), MALLOC_CAP_SPIRAM));
    if (pts != nullptr) {
        for (size_t i = 0; i < n; ++i) pts[i] = s_ring->at(first + i);
    } else {
        n = 0;
    }
    xSemaphoreGive(s_mutex);
    return pts;
}

void sendCsv(WebServer& server, uint32_t hours, bool russian) {
    // Excel с русскими настройками ждёт «;» между столбцами и запятую в
    // дробях, с английскими — «,» и точку. BOM — чтобы Excel понял UTF-8.
    const char sep = russian ? ';' : ',';
    server.sendHeader("Content-Disposition", "attachment; filename=\"aegisdesk_history.csv\"");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/csv; charset=utf-8", "");
    String chunk = "\xEF\xBB\xBF";
    chunk += russian ? "Время;CO2 ppm;PM2.5 мкг/м3;Температура °C;Влажность %;VOC;Радиация мкР/ч\r\n"
                     : "Time,CO2 ppm,PM2.5 ug/m3,Temperature C,Humidity %,VOC,Radiation uR/h\r\n";
    size_t n = 0;
    history::Point* pts = copyWindow(hours, n);
    for (size_t i = 0; i < n; ++i) {
        const time_t t = pts[i].time;
        struct tm lt;
        localtime_r(&t, &lt);  // время по поясу из настроек
        char line[128];
        int len = snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d", lt.tm_year + 1900, lt.tm_mon + 1,
                           lt.tm_mday, lt.tm_hour, lt.tm_min);
        for (int m = 0; m < history::METRIC_COUNT && len < (int)sizeof(line); ++m) {
            line[len++] = sep;
            const int16_t v = pts[i].value[m];
            if (v == history::NONE) continue;  // пустая ячейка
            const int dec = history::scale(history::Metric(m)) > 1 ? 1 : 0;
            len += snprintf(line + len, sizeof(line) - len, "%.*f", dec, history::decode(v, history::Metric(m)));
            if (russian && dec) {
                char* dot = strrchr(line, '.');
                if (dot != nullptr) *dot = ',';
            }
        }
        chunk += line;
        chunk += "\r\n";
        if (chunk.length() > 1000) {
            server.sendContent(chunk);
            chunk = "";
        }
    }
    server.sendContent(chunk);
    server.sendContent("");
    heap_caps_free(pts);
}

void sendJson(WebServer& server, uint32_t hours) {
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json; charset=utf-8", "");
    if (s_ring == nullptr) {
        server.sendContent("{}");
        server.sendContent("");
        return;
    }
    size_t n = 0;
    history::Point* pts = copyWindow(hours, n);
    if (pts == nullptr || n == 0) {
        server.sendContent("{\"t0\":0,\"step\":300,\"n\":0}");
        server.sendContent("");
        heap_caps_free(pts);
        return;
    }

    // Сетка с шагом 5 минут от первой точки: пропуски (часы были выключены) — null.
    const uint32_t t0 = pts[0].time;
    const size_t slots = (pts[n - 1].time - t0) / history::STEP_S + 1;
    String chunk;
    chunk.reserve(1200);
    chunk = "{\"t0\":";
    chunk += t0;
    chunk += ",\"step\":";
    chunk += history::STEP_S;
    chunk += ",\"n\":";
    chunk += slots;
    for (int m = 0; m < history::METRIC_COUNT; ++m) {
        chunk += ",\"";
        chunk += history::metricKey(history::Metric(m));
        chunk += "\":[";
        size_t k = 0;
        for (size_t slot = 0; slot < slots; ++slot) {
            if (slot) chunk += ',';
            const uint32_t t = t0 + slot * history::STEP_S;
            while (k < n && pts[k].time < t) ++k;
            const int16_t v = (k < n && pts[k].time == t) ? pts[k].value[m] : history::NONE;
            if (v == history::NONE) {
                chunk += "null";
            } else {
                chunk += String(history::decode(v, history::Metric(m)), history::scale(history::Metric(m)) > 1 ? 1 : 0);
            }
            if (chunk.length() > 1000) {
                server.sendContent(chunk);
                chunk = "";
            }
        }
        chunk += "]";
    }
    chunk += "}";
    server.sendContent(chunk);
    server.sendContent("");  // конец ответа
    heap_caps_free(pts);
}

}  // namespace history_log
