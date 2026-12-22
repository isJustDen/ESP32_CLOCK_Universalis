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

#include <algorithm>

#include "core/state.h"
#include "history.h"

namespace history_log {

static constexpr time_t MIN_VALID_TIME = 1735689600;  // 2025 год: раньше — время не выставлено
static constexpr uint32_t SAMPLE_MS = 10000;
static constexpr uint32_t SAVE_MS = 30UL * 60UL * 1000UL;
static const char* FILE_NAME = "/history.bin";
static const char* TMP_NAME = "/history.tmp";
static const char* DAYS_TMP = "/days.tmp";
static const char* DAYS_FILE = "/days.bin";       // архив по дням: записи DayRecord подряд
static uint32_t s_lastDay = 0;                    // последняя записанная дата ГГГГММДД

static history::Ring* s_ring = nullptr;
static SemaphoreHandle_t s_mutex = nullptr;
static bool s_fsOk = false;

static SemaphoreHandle_t s_saveMutex = nullptr;  // сохраняет один: задача истории или flush()

static File openChecked(const char* name, history::FileHeader& h, size_t& n) {
    File f = LittleFS.open(name, "r");
    n = 0;
    if (!f) return f;
    const size_t fileSize = f.size();
    if (f.read(reinterpret_cast<uint8_t*>(&h), sizeof(h)) == sizeof(h)) {
        n = history::pointsInFile(h, fileSize, history::CAPACITY);
    }
    return f;
}

static void load() {
    history::FileHeader h = {};
    size_t n = 0;
    File f = openChecked(FILE_NAME, h, n);
    if (n == 0) {
        // Старые прошивки сначала удаляли файл, потом переименовывали новый:
        // питание пропало между ними — вся неделя осталась во временном файле.
        if (f) f.close();
        f = openChecked(TMP_NAME, h, n);
        if (n > 0) Serial.println("История: беру из временного файла");
    }
    if (n == 0) {
        if (f) f.close();
        Serial.println("История: файла нет, начинаю заново");
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        history::Point p;
        if (f.read(reinterpret_cast<uint8_t*>(&p), sizeof(p)) != sizeof(p)) break;
        s_ring->push(p);
    }
    f.close();
    Serial.printf("История: загружено %u точек\n", (unsigned)s_ring->size());
}

// Копия всего кольца в PSRAM (освободить heap_caps_free), nullptr — нет памяти
// или точек. Запись во флеш идёт десятые доли секунды: если держать мьютекс всё это
// время, графики на экране и в браузере ждали бы.
static history::Point* copyAll(size_t& n) {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    n = s_ring->size();
    history::Point* pts =
        n > 0 ? static_cast<history::Point*>(heap_caps_malloc(n * sizeof(history::Point), MALLOC_CAP_SPIRAM)) : nullptr;
    for (size_t i = 0; pts != nullptr && i < n; ++i) pts[i] = s_ring->at(i);
    xSemaphoreGive(s_mutex);
    return pts;
}

// Пишем во временный файл и переименовываем поверх старого. В LittleFS это
// одно неделимое действие: питание пропадёт в любой момент — останется либо
// старый файл, либо новый целиком. Удалять старый заранее нельзя.
static void save() {
    if (!s_fsOk) return;
    size_t n = 0;
    history::Point* pts = copyAll(n);
    if (pts == nullptr) {
        if (n > 0) Serial.println("История: нет памяти для сохранения");
        return;
    }
    xSemaphoreTake(s_saveMutex, portMAX_DELAY);
    bool ok = false;
    File f = LittleFS.open(TMP_NAME, "w");
    if (f) {
        const history::FileHeader h = {history::FILE_MAGIC, static_cast<uint32_t>(n)};
        const size_t bytes = n * sizeof(history::Point);
        ok = f.write(reinterpret_cast<const uint8_t*>(&h), sizeof(h)) == sizeof(h) &&
             f.write(reinterpret_cast<const uint8_t*>(pts), bytes) == bytes;
        f.close();
    }
    ok = ok && LittleFS.rename(TMP_NAME, FILE_NAME);
    xSemaphoreGive(s_saveMutex);
    heap_caps_free(pts);
    if (!ok) Serial.println("История: не удалось сохранить (место во флеш?)");
}

void flush() {
    if (s_ring != nullptr) save();
}

// --- Архив по дням ------------------------------------------------------------------------
static uint32_t dateNumber(const struct tm& t) {
    return static_cast<uint32_t>((t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday);
}

// Дата последней записи в файле (0 — файла нет).
static uint32_t lastDayInFile() {
    File f = LittleFS.open(DAYS_FILE, "r");
    if (!f) return 0;
    history::DayRecord r = {};
    const size_t n = f.size() / sizeof(r);
    if (n > 0 && f.seek((n - 1) * sizeof(r)) && f.read(reinterpret_cast<uint8_t*>(&r), sizeof(r)) == sizeof(r)) {
        f.close();
        return r.date;
    }
    f.close();
    return 0;
}

// Дописать запись. Больше DAYS_CAPACITY — переписать файл без самых старых.
static void appendDay(const history::DayRecord& rec) {
    File f = LittleFS.open(DAYS_FILE, "a");
    if (!f) return;
    f.write(reinterpret_cast<const uint8_t*>(&rec), sizeof(rec));
    const size_t n = f.size() / sizeof(rec);
    f.close();
    if (n <= history::DAYS_CAPACITY) return;
    File in = LittleFS.open(DAYS_FILE, "r");
    File out = LittleFS.open(DAYS_TMP, "w");
    if (!in || !out) return;
    in.seek((n - history::DAYS_CAPACITY) * sizeof(rec));
    history::DayRecord r;
    bool ok = true;
    while (in.read(reinterpret_cast<uint8_t*>(&r), sizeof(r)) == sizeof(r)) {
        ok = ok && out.write(reinterpret_cast<const uint8_t*>(&r), sizeof(r)) == sizeof(r);
    }
    in.close();
    out.close();
    // Поверх старого, без удаления: см. save(). Не вышло — остаётся старый
    // файл с одной лишней записью, это безвредно.
    if (!ok || !LittleFS.rename(DAYS_TMP, DAYS_FILE)) Serial.println("История: архив по дням не сократить");
}

// Наступили новые сутки (или часы включились после полуночи) — посчитать
// вчерашний день из недельного кольца и дописать в архив.
static void archiveYesterday(time_t now) {
    struct tm today;
    localtime_r(&now, &today);
    today.tm_hour = today.tm_min = today.tm_sec = 0;
    today.tm_isdst = -1;
    const time_t todayStart = mktime(&today);
    struct tm y = today;
    y.tm_mday -= 1;  // mktime сам перейдёт через начало месяца и года
    y.tm_isdst = -1;
    const time_t yStart = mktime(&y);
    struct tm yNorm;
    localtime_r(&yStart, &yNorm);
    const uint32_t yDate = dateNumber(yNorm);
    if (yDate <= s_lastDay) return;  // уже записан
    s_lastDay = yDate;               // даже без данных: не пробовать каждые 10 с
    history::DayRecord rec;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool any = history::daySummary(*s_ring, static_cast<uint32_t>(yStart), static_cast<uint32_t>(todayStart),
                                         yDate, rec);
    xSemaphoreGive(s_mutex);
    if (any && s_fsOk) {
        appendDay(rec);
        Serial.printf("История: день %lu записан в архив\n", (unsigned long)yDate);
    }
}

void sendDaysCsv(WebServer& server, bool russian) {
    const char sep = russian ? ';' : ',';
    server.sendHeader("Content-Disposition", "attachment; filename=\"aegisdesk_days.csv\"");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/csv; charset=utf-8", "");
    String chunk = "\xEF\xBB\xBF";
    static const char* const RU[] = {"CO2", "PM2.5", "Темп.", "Влажн.", "VOC", "Радиация"};
    static const char* const EN[] = {"CO2", "PM2.5", "Temp", "Humidity", "VOC", "Radiation"};
    chunk += russian ? "Дата" : "Date";
    for (int m = 0; m < history::METRIC_COUNT; ++m) {
        const char* name = russian ? RU[m] : EN[m];
        chunk += sep;
        chunk += name;
        chunk += russian ? " мин" : " min";
        chunk += sep;
        chunk += name;
        chunk += russian ? " сред" : " avg";
        chunk += sep;
        chunk += name;
        chunk += russian ? " макс" : " max";
    }
    chunk += "\r\n";
    File f = s_fsOk ? LittleFS.open(DAYS_FILE, "r") : File();
    history::DayRecord r;
    while (f && f.read(reinterpret_cast<uint8_t*>(&r), sizeof(r)) == sizeof(r)) {
        char line[200];
        int len = snprintf(line, sizeof(line), "%04lu-%02lu-%02lu", (unsigned long)(r.date / 10000),
                           (unsigned long)(r.date / 100 % 100), (unsigned long)(r.date % 100));
        for (int m = 0; m < history::METRIC_COUNT; ++m) {
            const int16_t vals[3] = {r.min[m], r.avg[m], r.max[m]};
            for (int16_t v : vals) {
                if (len >= (int)sizeof(line) - 12) break;
                line[len++] = sep;
                if (v == history::NONE) continue;
                const int dec = history::scale(history::Metric(m)) > 1 ? 1 : 0;
                const int start = len;
                len += snprintf(line + len, sizeof(line) - len, "%.*f", dec, history::decode(v, history::Metric(m)));
                if (russian && dec) {
                    for (int k = start; k < len; ++k) {
                        if (line[k] == '.') line[k] = ',';
                    }
                }
            }
        }
        line[len] = '\0';
        chunk += line;
        chunk += "\r\n";
        if (chunk.length() > 1000) {
            server.sendContent(chunk);
            chunk = "";
        }
    }
    if (f) f.close();
    server.sendContent(chunk);
    server.sendContent("");
}

static void taskBody(void*) {
    history::Averager avg;
    uint32_t lastSaveMs = millis();
    bool wasUsb = true;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(SAMPLE_MS));
        const time_t now = time(nullptr);
        const state::Snapshot s = state::get();
        // Перешли на аккумулятор: он может сесть раньше следующей записи.
        if (wasUsb && !s.usbPower) {
            lastSaveMs = millis();
            save();
        }
        wasUsb = s.usbPower;
        if (now < MIN_VALID_TIME) {
            continue;  // время ещё не известно
        }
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
        archiveYesterday(now);
        if (millis() - lastSaveMs >= SAVE_MS) {
            lastSaveMs = millis();
            save();
        }
    }
}

void start() {
    void* mem = heap_caps_malloc(history::CAPACITY * sizeof(history::Point), MALLOC_CAP_SPIRAM);
    s_mutex = xSemaphoreCreateMutex();
    s_saveMutex = xSemaphoreCreateMutex();
    if (mem == nullptr || s_mutex == nullptr || s_saveMutex == nullptr) {
        Serial.println("История: нет памяти");
        return;
    }
    s_ring = new history::Ring(static_cast<history::Point*>(mem), history::CAPACITY);
    // true — отформатировать раздел, если он пустой или от старой таблицы разделов.
    s_fsOk = LittleFS.begin(true);
    if (s_fsOk) {
        load();
        // Архив остался только во временном файле (та же история, что с неделей).
        if (!LittleFS.exists(DAYS_FILE) && LittleFS.exists(DAYS_TMP)) LittleFS.rename(DAYS_TMP, DAYS_FILE);
        s_lastDay = lastDayInFile();
    } else {
        Serial.println("История: LittleFS не запустилась, храню только до перезагрузки");
    }
    // Ядро 0, приоритет 1: работа раз в 10 с.
    xTaskCreatePinnedToCore(taskBody, "history", 4096, nullptr, 1, nullptr, 0);
}

size_t size() { return s_ring != nullptr ? s_ring->size() : 0; }

bool summary(uint32_t hours, history::DayRecord& out) {
    if (s_ring == nullptr) return false;
    const uint32_t now = static_cast<uint32_t>(time(nullptr));
    if (now < MIN_VALID_TIME) return false;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const bool any = history::daySummary(*s_ring, now - hours * 3600, now + 1, 0, out);
    xSemaphoreGive(s_mutex);
    return any;
}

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

// Полдень даты YYYYMMDD по местному времени: разница двух полдней / 86400 —
// целое число суток даже при переходе на летнее время.
static time_t noonOf(uint32_t date) {
    struct tm t = {};
    t.tm_year = static_cast<int>(date / 10000) - 1900;
    t.tm_mon = static_cast<int>(date / 100 % 100) - 1;
    t.tm_mday = static_cast<int>(date % 100);
    t.tm_hour = 12;
    t.tm_isdst = -1;
    return mktime(&t);
}

size_t daySeries(history::Metric metric, uint32_t days, float* out, size_t count, float& lo, float& hi) {
    static constexpr size_t MAX_COUNT = 200;
    if (count > MAX_COUNT) count = MAX_COUNT;
    float sum[MAX_COUNT] = {};
    uint16_t num[MAX_COUNT] = {};
    for (size_t i = 0; i < count; ++i) out[i] = NAN;
    lo = NAN;
    hi = NAN;
    const time_t now = time(nullptr);
    if (!s_fsOk || count == 0 || days == 0 || now < MIN_VALID_TIME) return 0;
    struct tm today;
    localtime_r(&now, &today);
    const time_t todayNoon = noonOf(dateNumber(today));

    File f = LittleFS.open(DAYS_FILE, "r");
    if (!f) return 0;
    // Нужны только последние days записей (по одной на сутки): с них и читаем.
    const size_t n = f.size() / sizeof(history::DayRecord);
    if (n > days) f.seek((n - days) * sizeof(history::DayRecord));
    history::DayRecord r;
    while (f.read(reinterpret_cast<uint8_t*>(&r), sizeof(r)) == sizeof(r)) {
        if (r.avg[metric] == history::NONE) continue;
        const long ago = lroundf(static_cast<float>(difftime(todayNoon, noonOf(r.date))) / 86400.0f);
        if (ago < 1 || ago > static_cast<long>(days)) continue;
        // Сутки «ago дней назад» → отрезок; самый правый — вчера.
        const size_t idx = static_cast<size_t>((days - ago) * count / days);
        if (idx >= count) continue;
        sum[idx] += history::decode(r.avg[metric], metric);
        ++num[idx];
        const float dmin = history::decode(r.min[metric], metric);
        const float dmax = history::decode(r.max[metric], metric);
        if (isnan(lo) || dmin < lo) lo = dmin;
        if (isnan(hi) || dmax > hi) hi = dmax;
    }
    f.close();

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
        // Оставляем место под '\0': разделитель затирает конец строки, и если
        // последнее значение пустое (NONE), без явного '\0' в файл ушёл бы
        // мусор со стека (разбор 15.12).
        for (int m = 0; m < history::METRIC_COUNT && len < (int)sizeof(line) - 1; ++m) {
            line[len++] = sep;
            line[len] = '\0';
            const int16_t v = pts[i].value[m];
            if (v == history::NONE) continue;  // пустая ячейка
            const int dec = history::scale(history::Metric(m)) > 1 ? 1 : 0;
            const int w = snprintf(line + len, sizeof(line) - len, "%.*f", dec, history::decode(v, history::Metric(m)));
            // snprintf возвращает «сколько хотел бы записать»: не выходим за буфер.
            if (w > 0) len = std::min<int>(len + w, (int)sizeof(line) - 1);
            if (russian && dec) {
                char* dot = strrchr(line, '.');
                if (dot != nullptr) *dot = ',';
            }
        }
        line[std::min<int>(len, (int)sizeof(line) - 1)] = '\0';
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
