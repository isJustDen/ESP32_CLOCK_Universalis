// audio.cpp — описание модуля в audio.h

#include "audio.h"

#include <Arduino.h>
#include <Audio.h>  // ESP32-audioI2S
#include <LittleFS.h>
#include <math.h>
#include <WiFi.h>
#include <driver/gpio.h>
#include <driver/i2s_std.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "audio_dsp.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/pcf8574.h"
#include "pins.h"
#include "services/voice.h"
#include "services/wake_word.h"

namespace audio {

namespace ex = pins::expander;
using state::SoundMode;

// --- Команды из других задач ------------------------------------------------------------
enum class CmdType : uint8_t { Play, Stop, Next, Volume, VolumeTemp, Listen, Answer, AnswerDone, Beep };

struct Cmd {
    CmdType type;
    int value;
    char url[URL_SIZE];
};

static QueueHandle_t s_queue = nullptr;

// waitMs — сколько ждать места в очереди. false — команда не попала в очередь.
static bool send(CmdType type, int value = 0, const char* url = nullptr, uint32_t waitMs = 0) {
    if (s_queue == nullptr) {
        return false;
    }
    Cmd c{};
    c.type = type;
    c.value = value;
    if (url != nullptr) {
        snprintf(c.url, sizeof(c.url), "%s", url);
    }
    // Очередь полна — обычная команда теряется, это не страшно.
    return xQueueSend(s_queue, &c, pdMS_TO_TICKS(waitMs)) == pdTRUE;
}

// Ответ голоса терять нельзя: без него звук остался бы в режиме «Думаю...»
// (пачка 22.12, A4). Ждём место в очереди и повторяем. Вызывать только из
// чужих задач: сама задача звука ждала бы саму себя.
static void sendAnswer(CmdType type, const char* url = nullptr) {
    for (int i = 0; i < 6; ++i) {
        if (send(type, 0, url, 500)) return;
    }
    Serial.println("Звук: очередь занята 3 с, ответ голоса потерян");
}

void radioPlay(int index) { send(CmdType::Play, index); }
void radioStop() { send(CmdType::Stop); }
void radioNext(int dir) { send(CmdType::Next, dir); }
void setVolume(int volume) { send(CmdType::Volume, volume); }
void setVolumeTemporary(int volume) { send(CmdType::VolumeTemp, volume); }
void listen() { send(CmdType::Listen); }
void playAnswer(const char* url) { sendAnswer(CmdType::Answer, url); }
void answerDone() { sendAnswer(CmdType::AnswerDone); }
void beep() { send(CmdType::Beep); }

// --- Станции ------------------------------------------------------------------------------
static audio_dsp::Station s_stations[audio_dsp::MAX_STATIONS];
static int s_stationCount = 0;
static SemaphoreHandle_t s_stationsMutex = nullptr;
static volatile uint32_t s_stationsVersion = 0;  // +1 при каждой перечитке списка
static volatile bool s_playNewest = false;       // после перечитки включить последнюю станцию

static void loadStations(const settings::Config& cfg) {
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    s_stationCount = audio_dsp::parseStations(cfg.radio.c_str(), s_stations, audio_dsp::MAX_STATIONS);
    if (s_stationCount == 0) {
        if (cfg.radio.length() > 0) {
            Serial.println("Радио: в настройке radio нет ни одной правильной станции, беру встроенные");
        }
        s_stationCount = audio_dsp::parseStations(audio_dsp::DEFAULT_STATIONS, s_stations,
                                                  audio_dsp::MAX_STATIONS);
    }
    s_stationsVersion = s_stationsVersion + 1;
    xSemaphoreGive(s_stationsMutex);
}

uint32_t stationsVersion() { return s_stationsVersion; }

void playNewestAfterReload() { s_playNewest = true; }

// Номер станции с таким адресом в текущем списке, -1 — нет.
static int findStationByUrl(const char* url) {
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    int found = -1;
    for (int i = 0; i < s_stationCount && found < 0; ++i) {
        if (strcmp(s_stations[i].url, url) == 0) found = i;
    }
    xSemaphoreGive(s_stationsMutex);
    return found;
}

int stationCount() {
    if (s_stationsMutex == nullptr) return 0;
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    const int n = s_stationCount;
    xSemaphoreGive(s_stationsMutex);
    return n;
}

void stationName(int index, char* out, size_t size) {
    out[0] = '\0';
    if (s_stationsMutex == nullptr) return;
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    if (index >= 0 && index < s_stationCount) {
        snprintf(out, size, "%s", s_stations[index].name);
    }
    xSemaphoreGive(s_stationsMutex);
}

void stationUrl(int index, char* out, size_t size) {
    out[0] = '\0';
    if (s_stationsMutex == nullptr) return;
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    if (index >= 0 && index < s_stationCount) {
        snprintf(out, size, "%s", s_stations[index].url);
    }
    xSemaphoreGive(s_stationsMutex);
}

// --- Плеер ----------------------------------------------------------------------------------
static Audio* s_audio = nullptr;
static SoundMode s_mode = SoundMode::Idle;
static int s_station = 0;          // последняя выбранная станция
static bool s_resumeRadio = false; // после ответа вернуть радио
static volatile bool s_eof = false;
static uint32_t s_modeSinceMs = 0;
// Подключение 3 с + отправка записи + ожидание ответа 30 с (services/voice) и запас.
static constexpr uint32_t THINKING_MAX_MS = 45000;
static uint32_t s_volumeDirtyMs = 0;  // когда громкость меняли энкодером (сохраним позже)

static void setMode(SoundMode m) {
    s_mode = m;
    s_modeSinceMs = millis();
    state::modify([&](state::Snapshot& s) {
        s.sound = m;
        if (m != SoundMode::Radio) {
            s.radioIndex = -1;
            s.radioName[0] = '\0';
            s.streamTitle[0] = '\0';
            s.streamInfo[0] = '\0';
        }
    });
}

// События библиотеки: название песни, конец файла, ошибки.
static void onAudioInfo(Audio::msg_t m) {
    switch (m.e) {
        case Audio::evt_streamtitle:
            if (m.msg != nullptr && m.msg[0] != '\0') {
                state::modify([&](state::Snapshot& s) {
                    snprintf(s.streamTitle, sizeof(s.streamTitle), "%s", m.msg);
                });
                Serial.printf("Радио: играет «%s»\n", m.msg);
            }
            break;
        case Audio::evt_bitrate:
            // Битрейт приходит строкой в бит/с; формат берём у библиотеки.
            if (m.msg != nullptr && s_audio != nullptr) {
                const unsigned long kbps = strtoul(m.msg, nullptr, 10) / 1000;
                const char* codec = s_audio->getCodecname();
                state::modify([&](state::Snapshot& s) {
                    if (kbps > 0) {
                        snprintf(s.streamInfo, sizeof(s.streamInfo), "%s %lu kbps", codec ? codec : "", kbps);
                    } else {
                        snprintf(s.streamInfo, sizeof(s.streamInfo), "%s", codec ? codec : "");
                    }
                });
            }
            break;
        case Audio::evt_eof:
            s_eof = true;
            break;
        case Audio::evt_log:
            if (m.msg != nullptr) {
                Serial.printf("Звук: %s\n", m.msg);
            }
            break;
        default:
            break;
    }
}

static bool playStation(int index) {
    const int count = stationCount();
    if (count == 0) {
        return false;
    }
    index = ((index % count) + count) % count;  // по кругу
    s_station = index;
    char name[32];
    char url[160];
    xSemaphoreTake(s_stationsMutex, portMAX_DELAY);
    snprintf(name, sizeof(name), "%s", s_stations[index].name);
    snprintf(url, sizeof(url), "%s", s_stations[index].url);
    xSemaphoreGive(s_stationsMutex);

    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Радио: нет Wi-Fi");
        return false;
    }
    Serial.printf("Радио: %d. %s\n", index + 1, name);
    s_eof = false;
    const bool ok = s_audio->connecttohost(url);
    if (!ok) {
        Serial.printf("Радио: «%s» не отвечает\n", name);
        setMode(SoundMode::Idle);
        return false;
    }
    setMode(SoundMode::Radio);
    state::modify([&](state::Snapshot& s) {
        s.radioIndex = index;
        snprintf(s.radioName, sizeof(s.radioName), "%s", name);
    });
    return true;
}

static void applyVolume(int v) {
    if (v < 0) v = 0;
    if (v > 21) v = 21;
    s_audio->setVolume((uint8_t)v);
    state::modify([&](state::Snapshot& s) { s.volume = v; });
}

// --- Микрофон --------------------------------------------------------------------------------
// I2S1, ведомый: такт BCLK/WS приходит с I2S0 (усилитель) по тем же ножкам.
static i2s_chan_handle_t s_mic = nullptr;
// Микрофон читают двое: слово-активатор (постоянно) и запись вопроса.
// Мьютекс — чтобы не читали одновременно; на время записи вопроса
// слово-активатор просто ждёт.
static SemaphoreHandle_t s_micMutex = nullptr;
static bool s_micOn = false;  // канал I2S1 включён (под мьютексом)

static void micSetEnabled(bool on) {
    xSemaphoreTake(s_micMutex, portMAX_DELAY);
    if (on != s_micOn && s_mic != nullptr) {
        if (on) {
            i2s_channel_enable(s_mic);
        } else {
            i2s_channel_disable(s_mic);
        }
        s_micOn = on;
    }
    xSemaphoreGive(s_micMutex);
}

static bool micBegin() {
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_SLAVE);
    cc.dma_desc_num = 6;
    cc.dma_frame_num = 512;
    if (i2s_new_channel(&cc, nullptr, &s_mic) != ESP_OK) {
        return false;
    }
    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(48000);
    // INMP441: 24 бита в 32-битном слоте, формат Philips. Вывод L/R
    // микрофона на GND = левый канал. Если запись — тишина, а L/R на 3,3 В,
    // поменяй LEFT на RIGHT.
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_MONO);
    sc.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = (gpio_num_t)pins::I2S_BCLK;
    sc.gpio_cfg.ws = (gpio_num_t)pins::I2S_WS;
    sc.gpio_cfg.dout = I2S_GPIO_UNUSED;
    sc.gpio_cfg.din = (gpio_num_t)pins::I2S_DIN;
    return i2s_channel_init_std_mode(s_mic, &sc) == ESP_OK;
}

// Запись одной фразы. Возвращает WAV в PSRAM или nullptr (ничего не сказал).
static constexpr uint32_t REC_RATE = 16000;
static constexpr size_t REC_MAX_SAMPLES = REC_RATE * 9;  // 9 с с запасом к пределу 8 с

static uint8_t* recordPhrase(size_t& wavSize) {
    uint8_t* wav = static_cast<uint8_t*>(
        heap_caps_malloc(audio_dsp::WAV_HEADER_SIZE + REC_MAX_SAMPLES * 2, MALLOC_CAP_SPIRAM));
    if (wav == nullptr) {
        Serial.println("Микрофон: нет памяти под запись");
        return nullptr;
    }
    int16_t* pcm = reinterpret_cast<int16_t*>(wav + audio_dsp::WAV_HEADER_SIZE);
    size_t samples = 0;

    static int32_t raw[1536];  // 32 мс при 48 кГц
    audio_dsp::Decimator dec;
    audio_dsp::PhraseDetector phrase;
    using St = audio_dsp::PhraseDetector::State;

    xSemaphoreTake(s_micMutex, portMAX_DELAY);
    const bool wasOn = s_micOn;
    if (!wasOn) {
        i2s_channel_enable(s_mic);
    }
    St st = St::Calibrating;
    float peakDb = -90.0f;
    while (st == St::Calibrating || st == St::Waiting || st == St::Speaking) {
        size_t bytes = 0;
        if (i2s_channel_read(s_mic, raw, sizeof(raw), &bytes, pdMS_TO_TICKS(200)) != ESP_OK ||
            bytes == 0) {
            Serial.println("Микрофон: нет данных (нет такта I2S или микрофон не подключён)");
            break;
        }
        const size_t room = REC_MAX_SAMPLES - samples;
        const size_t got = dec.process(raw, bytes / sizeof(int32_t), pcm + samples, room);
        const float db = audio_dsp::levelDb(pcm + samples, got);
        if (db > peakDb) peakDb = db;
        samples += got;
        st = phrase.update(db, (uint32_t)(got * 1000 / REC_RATE));
        if (samples >= REC_MAX_SAMPLES) {
            st = St::TooLong;
        }
    }
    if (!wasOn) {
        i2s_channel_disable(s_mic);
    }
    xSemaphoreGive(s_micMutex);

    Serial.printf("Микрофон: %.1f с, пик %.0f дБ, порог речи %.0f дБ\n",
                  (float)samples / REC_RATE, peakDb, phrase.thresholdDb());
    if (st != St::Done && st != St::TooLong) {
        heap_caps_free(wav);
        return nullptr;
    }
    audio_dsp::writeWavHeader(wav, REC_RATE, (uint32_t)(samples * 2));
    wavSize = audio_dsp::WAV_HEADER_SIZE + samples * 2;
    return wav;
}

static void finishAnswer();  // ниже: вернуть радио или тишину

static void startListening() {
    const state::Snapshot s = state::get();
    if (!s.micSwitchOn) {
        Serial.println("Голос: микрофон выключен (тумблер или настройка mic)");
        state::modify([](state::Snapshot& st) {
            snprintf(st.voiceReply, sizeof(st.voiceReply), "Микрофон выключен");
        });
        return;
    }
    if (!voice::configured()) {
        Serial.println("Голос: сервер не задан (set voice http://адрес:8765)");
        state::modify([](state::Snapshot& st) {
            snprintf(st.voiceReply, sizeof(st.voiceReply), "Сервер голоса не задан");
        });
        return;
    }
    if (s_mode == SoundMode::Listening || s_mode == SoundMode::Thinking) {
        return;  // уже идёт
    }
    s_resumeRadio = s_mode == SoundMode::Radio || (s_mode == SoundMode::Speaking && s_resumeRadio);
    if (s_audio->isRunning()) {
        s_audio->stopSong();  // музыка не должна попасть в микрофон
    }
    pcf8574::setOutput(ex::AMP_SD, false);
    setMode(SoundMode::Listening);
    state::modify([](state::Snapshot& st) {
        st.voiceHeard[0] = '\0';
        snprintf(st.voiceReply, sizeof(st.voiceReply), "Слушаю...");
    });
    Serial.println("Голос: слушаю");

    size_t size = 0;
    uint8_t* wav = recordPhrase(size);
    if (wav == nullptr) {
        state::modify([](state::Snapshot& st) {
            snprintf(st.voiceReply, sizeof(st.voiceReply), "Ничего не услышал");
        });
        finishAnswer();
        wake_word::rearm();
        return;
    }
    setMode(SoundMode::Thinking);
    state::modify([](state::Snapshot& st) {
        snprintf(st.voiceReply, sizeof(st.voiceReply), "Думаю...");
    });
    if (!voice::submit(wav, size)) {
        heap_caps_free(wav);
        finishAnswer();
    }
    wake_word::rearm();  // забыть хвост слова, чтобы оно не сработало второй раз
}

// --- Слово-активатор ------------------------------------------------------------------------
// Источник звука для слова-активатора: 16 кГц, 16 бит, моно, ровно len байт.
static esp_err_t wakeFill(void* out, size_t len, size_t* bytesRead) {
    static audio_dsp::Decimator dec;
    static int32_t raw[1536];
    xSemaphoreTake(s_micMutex, portMAX_DELAY);
    if (!s_micOn) {
        xSemaphoreGive(s_micMutex);
        *bytesRead = 0;
        return ESP_FAIL;  // слово-активатор подождёт 100 мс и спросит снова
    }
    int16_t* dst = static_cast<int16_t*>(out);
    const size_t need = len / sizeof(int16_t);
    size_t done = 0;
    while (done < need) {
        // 3 отсчёта 48 кГц на 1 отсчёт 16 кГц; кратно 3 — выход ровно в 3 раза меньше.
        const size_t want = (need - done) * 3 < 1536 ? (need - done) * 3 : 1536;
        size_t bytes = 0;
        if (i2s_channel_read(s_mic, raw, want * sizeof(int32_t), &bytes, pdMS_TO_TICKS(200)) !=
                ESP_OK ||
            bytes == 0) {
            break;
        }
        done += dec.process(raw, bytes / sizeof(int32_t), dst + done, need - done);
    }
    xSemaphoreGive(s_micMutex);
    *bytesRead = done * sizeof(int16_t);
    return done == need ? ESP_OK : ESP_FAIL;
}

// Слово услышано (вызывается из задачи слова-активатора) — как долгое нажатие.
static void onWake() { listen(); }

// Ответ закончился (или его не было): вернуть радио, если играло.
static void finishAnswer() {
    if (s_resumeRadio) {
        s_resumeRadio = false;
        playStation(s_station);
    } else {
        setMode(SoundMode::Idle);
    }
}

// --- Сигнал: три коротких «пи» без интернета -------------------------------------------
// Звук — WAV в LittleFS: создаём при первом сигнале (16 кГц, моно, 16 бит,
// 3 x 0,15 с тона 1 кГц с паузами — около 30 КБ). Играем тем же путём,
// что ответ голоса (режим Speaking), поэтому радио после сигнала вернётся.
static constexpr const char* BEEP_PATH = "/beep.wav";

static bool makeBeepFile() {
    if (!LittleFS.begin(true)) return false;  // уже смонтирована историей — просто true
    if (LittleFS.exists(BEEP_PATH)) return true;
    constexpr uint32_t RATE = 16000;
    constexpr uint32_t SAMPLES = RATE * 9 / 10;  // 0,9 с
    File f = LittleFS.open(BEEP_PATH, "w");
    if (!f) return false;
    auto put32 = [&](uint32_t v) { f.write(reinterpret_cast<const uint8_t*>(&v), 4); };
    auto put16 = [&](uint16_t v) { f.write(reinterpret_cast<const uint8_t*>(&v), 2); };
    f.write(reinterpret_cast<const uint8_t*>("RIFF"), 4);
    put32(36 + SAMPLES * 2);
    f.write(reinterpret_cast<const uint8_t*>("WAVEfmt "), 8);
    put32(16);
    put16(1);  // PCM
    put16(1);  // моно
    put32(RATE);
    put32(RATE * 2);
    put16(2);
    put16(16);
    f.write(reinterpret_cast<const uint8_t*>("data"), 4);
    put32(SAMPLES * 2);
    int16_t buf[256];
    for (uint32_t i = 0; i < SAMPLES; i += 256) {
        for (uint32_t k = 0; k < 256; ++k) {
            const uint32_t n = i + k;
            const uint32_t inPart = n % (RATE * 3 / 10);  // «пи» 0,15 с + пауза 0,15 с
            const bool on = n < SAMPLES && inPart < RATE * 15 / 100;
            buf[k] = on ? static_cast<int16_t>(12000.0f * sinf(2.0f * static_cast<float>(M_PI) * 1000.0f * n / RATE)) : 0;
        }
        const uint32_t left = SAMPLES - i;
        f.write(reinterpret_cast<const uint8_t*>(buf), (left < 256 ? left : 256) * 2);
    }
    f.close();
    Serial.println("Звук: файл сигнала создан");
    return true;
}

static void playBeep() {
    // Голос важнее: пока слушаем или отвечаем, сигнал пропускаем.
    if (s_mode != SoundMode::Idle && s_mode != SoundMode::Radio) return;
    if (!makeBeepFile()) {
        Serial.println("Звук: нет файловой системы для сигнала");
        return;
    }
    const bool wasRadio = s_mode == SoundMode::Radio;
    if (wasRadio) s_audio->stopSong();
    if (s_audio->connecttoFS(LittleFS, BEEP_PATH)) {
        s_resumeRadio = wasRadio;
        s_eof = false;
        setMode(SoundMode::Speaking);
    } else if (wasRadio) {
        playStation(s_station);
    }
}

static void handle(const Cmd& c) {
    // Пока идёт голосовой вопрос, команды радио не перебивают ответ:
    // они меняют то, что включится после него («включи радио» — сначала
    // ответ «включаю», потом музыка).
    const bool busy = s_mode == SoundMode::Thinking || s_mode == SoundMode::Speaking;
    if (busy && (c.type == CmdType::Play || c.type == CmdType::Stop || c.type == CmdType::Next)) {
        const int count = stationCount();
        if (c.type == CmdType::Play && c.value >= 0 && count > 0) {
            s_station = c.value % count;
        } else if (c.type == CmdType::Next && count > 0) {
            s_station = (s_station + (c.value >= 0 ? 1 : -1) + count) % count;
        }
        s_resumeRadio = c.type != CmdType::Stop;
        return;
    }
    switch (c.type) {
        case CmdType::Play:
            s_resumeRadio = false;
            playStation(c.value < 0 ? s_station : c.value);
            break;
        case CmdType::Stop:
            s_resumeRadio = false;
            s_audio->stopSong();
            setMode(SoundMode::Idle);
            Serial.println("Радио: выключено");
            break;
        case CmdType::Next:
            s_resumeRadio = false;
            playStation(s_station + (c.value >= 0 ? 1 : -1));
            break;
        case CmdType::Volume:
            applyVolume(c.value);
            settings::set("vol", String(state::get().volume));
            break;
        case CmdType::VolumeTemp:  // будильник: плавный рост, в настройки не пишем
            applyVolume(c.value);
            break;
        case CmdType::Listen:
            startListening();
            break;
        case CmdType::Answer:
            // Опоздавший ответ (сторож уже вышел из «Думаю...»): играть его
            // поверх радио поздно.
            if (s_mode != SoundMode::Thinking) {
                Serial.println("Голос: ответ пришёл слишком поздно, пропускаю");
                break;
            }
            if (c.url[0] != '\0' && s_audio->connecttohost(c.url)) {
                s_eof = false;
                setMode(SoundMode::Speaking);
            } else {
                finishAnswer();
            }
            break;
        case CmdType::AnswerDone:
            if (s_mode == SoundMode::Thinking) {
                finishAnswer();
            }
            break;
        case CmdType::Beep:
            playBeep();
            break;
    }
}

// --- Энкодер ---------------------------------------------------------------------------------
struct EncoderWatch {
    int32_t count;
    uint32_t clicks;
    uint32_t longPresses;
};

static void pollEncoder(EncoderWatch& w) {
    const state::Snapshot s = state::get();
    const int32_t step = s.encoderCount - w.count;
    const bool click = s.clicks != w.clicks;
    const bool longPress = s.longPresses != w.longPresses;
    w = {s.encoderCount, s.clicks, s.longPresses};

    if (step != 0 && (s_mode == SoundMode::Radio || s_mode == SoundMode::Speaking)) {
        applyVolume(s.volume + step);
        s_volumeDirtyMs = millis();  // в память — через 3 с после последнего щелчка
    }
    if (click) {
        Cmd c{};
        c.type = s_mode == SoundMode::Radio ? CmdType::Stop : CmdType::Play;
        c.value = -1;
        handle(c);
    }
    if (longPress) {
        startListening();
    }
}

// --- Задача ------------------------------------------------------------------------------------
static void taskBody(void*) {
    settings::Config cfg = settings::get();
    uint32_t cfgVersion = settings::version();
    loadStations(cfg);

    // Порядок важен: сначала микрофон (ведомый), потом усилитель (ведущий),
    // потом разрешить вход на общих ножках такта — иначе ведущий отключит
    // их как входы и микрофон не услышит такт.
    s_micMutex = xSemaphoreCreateMutex();
    const bool micOk = micBegin();
    s_audio = new Audio(I2S_NUM_0);
    Audio::audio_info_callback = onAudioInfo;
    const bool ampOk = s_audio->setPinout(pins::I2S_BCLK, pins::I2S_WS, pins::I2S_DOUT);
    gpio_input_enable((gpio_num_t)pins::I2S_BCLK);
    gpio_input_enable((gpio_num_t)pins::I2S_WS);
    // Выход всегда 48 кГц: такт не меняется, микрофон его не теряет.
    s_audio->setOutputSampleRate(Audio::SR_48000);
    // Декодер MP3/AAC — на ядро 1. На ядре 0 Wi-Fi, TLS Telegram и курсов,
    // веб, камера: во время TLS-рукопожатия декодер там не успевал бы,
    // и радио щёлкало. На ядре 1 только экран и слово-активатор.
    s_audio->setAudioTaskCore(1);
    applyVolume(cfg.volume.length() > 0 ? cfg.volume.toInt() : 10);
    Serial.printf("Звук: усилитель %s, микрофон %s, станций %d\n", ampOk ? "готов" : "ОШИБКА",
                  micOk ? "готов" : "ОШИБКА", stationCount());

    // Слово-активатор: запускаем один раз; дальше только пауза/продолжение.
    // set wake 0 или не хватило памяти — работает как раньше, по энкодеру.
    const bool wakeAvailable = micOk && wake_word::start(wakeFill, onWake);
    bool wakeActive = false;
    if (wakeAvailable) {
        wake_word::pause();  // включит цикл ниже, если тумблер микрофона включён
    }
    uint32_t lastWakeCheckMs = 0;

    EncoderWatch enc{};
    {
        const state::Snapshot s = state::get();
        enc = {s.encoderCount, s.clicks, s.longPresses};
    }
    bool ampOn = false;
    uint32_t lastActiveMs = 0;
    uint32_t lastEncMs = 0;
    uint32_t radioLostMs = 0;

    for (;;) {
        s_audio->loop();

        Cmd c;
        while (xQueueReceive(s_queue, &c, 0) == pdTRUE) {
            handle(c);
        }

        const uint32_t now = millis();
        if (now - lastEncMs >= 20) {
            lastEncMs = now;
            pollEncoder(enc);
        }

        if (settings::version() != cfgVersion) {
            cfgVersion = settings::version();
            const settings::Config fresh = settings::get();
            if (fresh.radio != cfg.radio) {
                // Список поменяли: номера могли сдвинуться. Ищем выбранную
                // станцию по адресу, чтобы ◀ ▶ и переподключение не сбились.
                char url[160];
                stationUrl(s_station, url, sizeof(url));
                loadStations(fresh);
                const int idx = findStationByUrl(url);
                s_station = idx >= 0 ? idx : 0;
                if (idx < 0 && !s_playNewest) {
                    // Играющую станцию удалили. Номер 0 — уже другая станция,
                    // а в динамике всё ещё старый поток: выключаем, чтобы
                    // экран не показывал одно, а играло другое. И после
                    // голосового ответа радио само не включается (было бы
                    // «не та» станция).
                    s_resumeRadio = false;
                    if (s_mode == SoundMode::Radio) {
                        s_audio->stopSong();
                        setMode(SoundMode::Idle);
                        Serial.println("Радио: играющую станцию удалили из списка — выключено");
                    }
                } else if (s_playNewest) {
                    // Только что добавили станцию с экрана: сразу включить —
                    // так видно, отвечает ли адрес (playStation пишет в лог).
                    s_playNewest = false;
                    s_resumeRadio = false;
                    playStation(stationCount() - 1);
                } else if (s_mode == SoundMode::Radio) {
                    state::modify([&](state::Snapshot& s) { s.radioIndex = s_station; });
                }
            }
            cfg = fresh;
        }

        // Слово-активатор слушает, только если тумблер микрофона включён
        // и не выключено настройкой wake. Иначе микрофон не читается вовсе.
        if (wakeAvailable && now - lastWakeCheckMs >= 200) {
            lastWakeCheckMs = now;
            const bool want = state::get().micSwitchOn && cfg.wake != "0";
            if (want != wakeActive) {
                wakeActive = want;
                if (want) {
                    micSetEnabled(true);
                    wake_word::resume();
                } else {
                    wake_word::pause();
                    micSetEnabled(false);
                }
                Serial.printf("Слово-активатор: %s\n", want ? "слушаю" : "выключен");
            }
        }

        // Громкость в NVS не на каждый щелчок энкодера (износ флеш), а когда крутить перестали.
        if (s_volumeDirtyMs != 0 && now - s_volumeDirtyMs > 3000) {
            s_volumeDirtyMs = 0;
            settings::set("vol", String(state::get().volume));
        }

        const bool running = s_audio->isRunning();

        // Ответ сервера доиграл.
        if (s_mode == SoundMode::Speaking && (s_eof || (!running && now - s_modeSinceMs > 2000))) {
            s_eof = false;
            finishAnswer();
        }

        // Сторож: «Думаю...» дольше, чем сервер вообще может отвечать, — ответ
        // потерялся. Без сторожа голос и радио молчали бы до перезагрузки.
        if (s_mode == SoundMode::Thinking && millis() - s_modeSinceMs > THINKING_MAX_MS) {
            Serial.println("Голос: ответа нет слишком долго, выхожу из «Думаю...»");
            state::modify([](state::Snapshot& st) {
                snprintf(st.voiceReply, sizeof(st.voiceReply), "Сервер голоса не ответил");
            });
            finishAnswer();
        }

        // Поток радио оборвался — переподключиться (не чаще раза в 10 с).
        if (s_mode == SoundMode::Radio && !running) {
            if (radioLostMs == 0) {
                radioLostMs = now;
            } else if (now - radioLostMs > 10000) {
                radioLostMs = 0;
                Serial.println("Радио: поток оборвался, переподключаюсь");
                playStation(s_station);
            }
        } else {
            radioLostMs = 0;
        }

        // Усилитель: включён, пока есть звук, выключается через 3 с тишины.
        if (running) {
            lastActiveMs = now;
        }
        const bool wantAmp = running || now - lastActiveMs < 3000;
        if (wantAmp != ampOn && s_mode != SoundMode::Listening) {
            ampOn = wantAmp;
            pcf8574::setOutput(ex::AMP_SD, ampOn);
        }

        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

void start() {
    s_queue = xQueueCreate(8, sizeof(Cmd));
    s_stationsMutex = xSemaphoreCreateMutex();
    // Ядро 0, приоритет 2: сеть потока, команды, микрофон. Декодер
    // библиотеки — в своей задаче на ядре 1 (см. setAudioTaskCore).
    xTaskCreatePinnedToCore(taskBody, "audio", 8192, nullptr, 2, nullptr, 0);
}

}  // namespace audio
