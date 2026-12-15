// wake_word.cpp — описание модуля в wake_word.h

#include "wake_word.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <frontend.h>  // ESPMicroSpeechFeatures: спектр звука
#include <frontend_util.h>

#include <new>

#include "core/settings.h"
#include "tensorflow/lite/micro/micro_allocator.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_resource_variable.h"
#include "tensorflow/lite/micro/schema/schema_generated.h"
#include "wake_detect.h"

// Запасная модель «Hey Jarvis» (assets/wake/hey_jarvis.tflite, вшита при сборке).
extern const uint8_t jarvisStart[] asm("_binary_assets_wake_hey_jarvis_tflite_start");

namespace wake_word {

static constexpr int SAMPLE_RATE = 16000;
static constexpr int STEP_SAMPLES = SAMPLE_RATE / 100;  // кусок 10 мс
static constexpr size_t ARENA_SIZE = 64 * 1024;  // память нейросети (моделям нужно 25-45 КБ)
static constexpr size_t VAR_ARENA_SIZE = 1024;   // память её внутренних переменных
static constexpr size_t MAX_MODEL_SIZE = 512 * 1024;
static constexpr size_t ERASE_BLOCK = 64 * 1024;
// Порог запасной модели — из её описания (probability_cutoff 0.97).
static constexpr uint8_t JARVIS_CUTOFF = 247;
static constexpr uint8_t WINDOW = 5;

static FillFn s_fill = nullptr;
static WakeFn s_onWake = nullptr;
static volatile bool s_paused = true;
static volatile bool s_rearm = false;
static volatile bool s_reload = true;
static volatile bool s_uploading = false;
static bool s_started = false;

// Модель и всё, что на неё ссылается, меняется только под этим мьютексом.
static SemaphoreHandle_t s_modelMutex = nullptr;
static const esp_partition_t* s_part = nullptr;
static esp_partition_mmap_handle_t s_mmap = 0;
static bool s_mmapped = false;
static char s_name[64] = "нет";

static uint8_t* s_arena = nullptr;
static uint8_t* s_varArena = nullptr;
static tflite::MicroInterpreter* s_interp = nullptr;
static tflite::MicroMutableOpResolver<20> s_ops;
alignas(tflite::MicroInterpreter) static uint8_t s_interpMem[sizeof(tflite::MicroInterpreter)];
static int s_step = 0;

static FrontendConfig s_feCfg;
static FrontendState s_fe;
static wake_detect::Detector s_detector;

// Операции, из которых состоят модели microWakeWord.
static bool registerOps() {
    return s_ops.AddCallOnce() == kTfLiteOk && s_ops.AddVarHandle() == kTfLiteOk &&
           s_ops.AddReshape() == kTfLiteOk && s_ops.AddReadVariable() == kTfLiteOk &&
           s_ops.AddStridedSlice() == kTfLiteOk && s_ops.AddConcatenation() == kTfLiteOk &&
           s_ops.AddAssignVariable() == kTfLiteOk && s_ops.AddConv2D() == kTfLiteOk &&
           s_ops.AddMul() == kTfLiteOk && s_ops.AddAdd() == kTfLiteOk &&
           s_ops.AddMean() == kTfLiteOk && s_ops.AddFullyConnected() == kTfLiteOk &&
           s_ops.AddLogistic() == kTfLiteOk && s_ops.AddQuantize() == kTfLiteOk &&
           s_ops.AddDepthwiseConv2D() == kTfLiteOk && s_ops.AddAveragePool2D() == kTfLiteOk &&
           s_ops.AddMaxPool2D() == kTfLiteOk && s_ops.AddPad() == kTfLiteOk &&
           s_ops.AddPack() == kTfLiteOk && s_ops.AddSplitV() == kTfLiteOk;
}

// Настройки спектра — ровно как при обучении моделей microWakeWord.
static bool frontendBegin() {
    s_feCfg.window.size_ms = 30;
    s_feCfg.window.step_size_ms = 10;
    s_feCfg.filterbank.num_channels = wake_detect::FEATURE_SIZE;
    s_feCfg.filterbank.lower_band_limit = 125.0f;
    s_feCfg.filterbank.upper_band_limit = 7500.0f;
    s_feCfg.noise_reduction.smoothing_bits = 10;
    s_feCfg.noise_reduction.even_smoothing = 0.025f;
    s_feCfg.noise_reduction.odd_smoothing = 0.06f;
    s_feCfg.noise_reduction.min_signal_remaining = 0.05f;
    s_feCfg.pcan_gain_control.enable_pcan = 1;
    s_feCfg.pcan_gain_control.strength = 0.95f;
    s_feCfg.pcan_gain_control.offset = 80.0f;
    s_feCfg.pcan_gain_control.gain_bits = 21;
    s_feCfg.log_scale.enable_log = 1;
    s_feCfg.log_scale.scale_shift = 6;
    return FrontendPopulateState(&s_feCfg, &s_fe, SAMPLE_RATE) != 0;
}

// --- Модель ---------------------------------------------------------------------

static void unloadModel() {
    if (s_interp != nullptr) {
        s_interp->~MicroInterpreter();
        s_interp = nullptr;
    }
    if (s_mmapped) {
        esp_partition_munmap(s_mmap);
        s_mmapped = false;
    }
}

// Своя модель из раздела model. nullptr — её нет или она повреждена.
static const uint8_t* customModel(wake_detect::ModelHeader& h) {
    if (s_part == nullptr || esp_partition_read(s_part, 0, &h, sizeof(h)) != ESP_OK ||
        !wake_detect::headerValid(h, MAX_MODEL_SIZE)) {
        return nullptr;
    }
    const void* ptr = nullptr;
    if (esp_partition_mmap(s_part, 0, wake_detect::HEADER_SIZE + h.size, ESP_PARTITION_MMAP_DATA,
                           &ptr, &s_mmap) != ESP_OK) {
        return nullptr;
    }
    s_mmapped = true;
    const uint8_t* model = static_cast<const uint8_t*>(ptr) + wake_detect::HEADER_SIZE;
    if (wake_detect::crc32(0, model, h.size) != h.crc32) {
        Serial.println("Слово-активатор: своя модель повреждена, беру запасную");
        unloadModel();
        return nullptr;
    }
    return model;
}

// Порог своей модели: настройка wakecut (0.5..0.99), по умолчанию 0.90.
static uint8_t customCutoff() {
    float c = settings::get().wakeCut.toFloat();
    if (c < 0.5f || c > 0.995f) c = 0.90f;
    return static_cast<uint8_t>(c * 255.0f + 0.5f);
}

static bool tryLoad(const uint8_t* data, const char* name, uint8_t cutoff) {
    const tflite::Model* model = tflite::GetModel(data);
    if (model->version() != TFLITE_SCHEMA_VERSION) {
        Serial.printf("Слово-активатор: модель %s другой версии TFLite\n", name);
        return false;
    }
    // Переменные модели (её «память» между кусками звука) — в своей маленькой арене.
    tflite::MicroAllocator* va = tflite::MicroAllocator::Create(s_varArena, VAR_ARENA_SIZE);
    tflite::MicroResourceVariables* vars = tflite::MicroResourceVariables::Create(va, 20);
    s_interp = new (s_interpMem) tflite::MicroInterpreter(model, s_ops, s_arena, ARENA_SIZE, vars);
    if (s_interp->AllocateTensors() != kTfLiteOk) {
        Serial.printf("Слово-активатор: модели %s не хватило памяти\n", name);
        unloadModel();
        return false;
    }
    TfLiteTensor* in = s_interp->input(0);
    TfLiteTensor* out = s_interp->output(0);
    if (in->dims->size != 3 || in->dims->data[2] != wake_detect::FEATURE_SIZE ||
        in->type != kTfLiteInt8 || out->type != kTfLiteUInt8) {
        Serial.printf("Слово-активатор: %s — не модель microWakeWord\n", name);
        unloadModel();
        return false;
    }
    s_step = 0;
    s_detector.configure(cutoff, WINDOW);
    snprintf(s_name, sizeof(s_name), "%s", name);
    Serial.printf("Слово-активатор: модель «%s», порог %.2f, память %u Б\n", name, cutoff / 255.0f,
                  (unsigned)s_interp->arena_used_bytes());
    return true;
}

static void loadModel() {
    unloadModel();
    wake_detect::ModelHeader h;
    const uint8_t* custom = customModel(h);
    if (custom != nullptr && tryLoad(custom, h.name, customCutoff())) {
        return;
    }
    unloadModel();
    if (!tryLoad(jarvisStart, "hey_jarvis (запасная)", JARVIS_CUTOFF)) {
        snprintf(s_name, sizeof(s_name), "нет (ошибка модели)");
    }
}

// --- Распознавание --------------------------------------------------------------

// Один кусок признаков -> вход нейросети. Ответ — раз в «шаг» модели
// (обычно 3 куска = 30 мс). true — есть новый ответ prob.
static bool inferSlice(const int8_t* features, uint8_t& prob) {
    TfLiteTensor* in = s_interp->input(0);
    const int stride = in->dims->data[1];
    s_step %= stride;
    memcpy(in->data.int8 + wake_detect::FEATURE_SIZE * s_step, features, wake_detect::FEATURE_SIZE);
    if (++s_step < stride) {
        return false;
    }
    if (s_interp->Invoke() != kTfLiteOk) {
        return false;
    }
    prob = s_interp->output(0)->data.uint8[0];
    return true;
}

static void taskBody(void*) {
    static int16_t samples[STEP_SAMPLES];
    int8_t features[wake_detect::FEATURE_SIZE];
    uint32_t cfgVersion = settings::version();
    String lastCut = settings::get().wakeCut;
    for (;;) {
        // Поменяли порог (wakecut) — перечитать модель с новым порогом.
        // Другие настройки (громкость сохраняется после каждого поворота)
        // модель не трогают: перезагрузка сбрасывала бы распознавание.
        if (settings::version() != cfgVersion) {
            cfgVersion = settings::version();
            const String cut = settings::get().wakeCut;
            if (cut != lastCut) {
                lastCut = cut;
                s_reload = true;
            }
        }
        if (s_reload && !s_uploading) {
            s_reload = false;
            xSemaphoreTake(s_modelMutex, portMAX_DELAY);
            loadModel();
            xSemaphoreGive(s_modelMutex);
            s_rearm = true;
        }
        if (s_paused || s_uploading) {
            vTaskDelay(pdMS_TO_TICKS(100));
            s_rearm = true;
            continue;
        }
        if (s_rearm) {
            s_rearm = false;
            FrontendReset(&s_fe);
            s_detector.reset();
        }
        size_t got = 0;
        if (s_fill(samples, sizeof(samples), &got) != ESP_OK || got != sizeof(samples)) {
            vTaskDelay(pdMS_TO_TICKS(100));  // микрофон выключен или нет такта I2S
            continue;
        }
        xSemaphoreTake(s_modelMutex, portMAX_DELAY);
        bool heard = false;
        if (s_interp != nullptr) {
            size_t done = 0;
            while (done < (size_t)STEP_SAMPLES) {
                size_t used = 0;
                const FrontendOutput fo =
                    FrontendProcessSamples(&s_fe, samples + done, STEP_SAMPLES - done, &used);
                done += used;
                if (fo.size == (size_t)wake_detect::FEATURE_SIZE) {
                    for (int i = 0; i < wake_detect::FEATURE_SIZE; ++i) {
                        features[i] = wake_detect::quantizeFeature(fo.values[i]);
                    }
                    uint8_t prob = 0;
                    const bool fresh = inferSlice(features, prob);
                    heard = s_detector.update(fresh, prob) || heard;
                }
                if (used == 0) break;
            }
        }
        xSemaphoreGive(s_modelMutex);
        if (heard) {
            Serial.printf("Слово-активатор: услышал «%s»\n", s_name);
            s_onWake();
        }
    }
}

bool start(FillFn fill, WakeFn onWake) {
    if (s_started) return true;
    s_fill = fill;
    s_onWake = onWake;
    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "model");
    // Память нейросети — в PSRAM: модель маленькая, скорости хватает,
    // а внутренняя память нужнее Wi-Fi и TLS.
    s_arena = static_cast<uint8_t*>(heap_caps_aligned_alloc(16, ARENA_SIZE, MALLOC_CAP_SPIRAM));
    s_varArena = static_cast<uint8_t*>(heap_caps_aligned_alloc(16, VAR_ARENA_SIZE, MALLOC_CAP_SPIRAM));
    s_modelMutex = xSemaphoreCreateMutex();
    if (s_arena == nullptr || s_varArena == nullptr || s_modelMutex == nullptr || !registerOps() ||
        !frontendBegin()) {
        Serial.println("Слово-активатор: не хватило памяти");
        return false;
    }
    // Ядро 1 (там же экран), приоритет 2: кусок 10 мс считается за 1-3 мс.
    if (xTaskCreatePinnedToCore(taskBody, "wake", 8192, nullptr, 2, nullptr, 1) != pdPASS) {
        return false;
    }
    s_started = true;
    return true;
}

bool running() { return s_started && !s_paused; }
void pause() { s_paused = true; }
void resume() { s_paused = false; }
void rearm() { s_rearm = true; }

void modelName(char* out, size_t size) { snprintf(out, size, "%s", s_name); }

// --- Загрузка своей модели --------------------------------------------------------

static size_t s_upSize = 0;
static size_t s_upErased = 0;
static uint32_t s_upCrc = 0;
static bool s_upOk = false;

// Остановить распознавание и отпустить модель: она читается прямо
// из флеш, которую сейчас будем стирать.
static void releaseModel(const char* status) {
    s_uploading = true;
    if (s_modelMutex != nullptr) xSemaphoreTake(s_modelMutex, portMAX_DELAY);
    unloadModel();
    snprintf(s_name, sizeof(s_name), "%s", status);
    if (s_modelMutex != nullptr) xSemaphoreGive(s_modelMutex);
}

bool uploadBegin() {
    if (s_part == nullptr) return false;
    releaseModel("загружается...");
    s_upSize = 0;
    s_upCrc = 0;
    // Первый блок (с заголовком) стираем сразу: недогруженная модель не запустится.
    s_upErased = ERASE_BLOCK;
    s_upOk = esp_partition_erase_range(s_part, 0, ERASE_BLOCK) == ESP_OK;
    return s_upOk;
}

bool uploadWrite(const uint8_t* data, size_t len) {
    if (!s_upOk) return false;
    if (s_upSize + len > MAX_MODEL_SIZE) {
        s_upOk = false;
        return false;
    }
    const size_t end = wake_detect::HEADER_SIZE + s_upSize + len;
    while (end > s_upErased) {  // стираем блоками по 64 КБ по мере записи
        if (esp_partition_erase_range(s_part, s_upErased, ERASE_BLOCK) != ESP_OK) {
            s_upOk = false;
            return false;
        }
        s_upErased += ERASE_BLOCK;
    }
    if (esp_partition_write(s_part, wake_detect::HEADER_SIZE + s_upSize, data, len) != ESP_OK) {
        s_upOk = false;
        return false;
    }
    s_upCrc = wake_detect::crc32(s_upCrc, data, len);
    s_upSize += len;
    return true;
}

bool uploadEnd(const char* fileName, char* err, size_t errSize) {
    bool ok = false;
    if (!s_upOk) {
        snprintf(err, errSize, "Ошибка записи во флеш или файл больше 512 КБ");
    } else if (s_upSize < 1024) {
        snprintf(err, errSize, "Файл слишком маленький — это точно .tflite?");
    } else {
        // Файл TFLite содержит метку «TFL3» с 4-го байта.
        char ident[4] = {};
        esp_partition_read(s_part, wake_detect::HEADER_SIZE + 4, ident, 4);
        if (memcmp(ident, "TFL3", 4) != 0) {
            snprintf(err, errSize, "Это не файл модели TFLite (.tflite)");
        } else {
            wake_detect::ModelHeader h = {};
            h.magic = wake_detect::MODEL_MAGIC;
            h.size = static_cast<uint32_t>(s_upSize);
            h.crc32 = s_upCrc;
            wake_detect::modelNameFromFile(fileName, h.name, sizeof(h.name));
            ok = esp_partition_write(s_part, 0, &h, sizeof(h)) == ESP_OK;
            if (!ok) {
                snprintf(err, errSize, "Не удалось записать заголовок");
            } else {
                Serial.printf("Слово-активатор: загружена модель «%s», %u Б\n", h.name,
                              (unsigned)s_upSize);
            }
        }
    }
    s_reload = true;  // своя не годится — поднимется запасная
    s_uploading = false;
    return ok;
}

void uploadAbort() {
    s_upOk = false;
    s_reload = true;
    s_uploading = false;
}

void removeCustom() {
    if (s_part == nullptr) return;
    releaseModel("переключаюсь...");
    esp_partition_erase_range(s_part, 0, 4096);  // стереть только заголовок
    Serial.println("Слово-активатор: своя модель удалена");
    s_reload = true;
    s_uploading = false;
}

}  // namespace wake_word
