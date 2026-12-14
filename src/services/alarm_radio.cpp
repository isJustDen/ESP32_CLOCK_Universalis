// alarm_radio.cpp — описание модуля в alarm_radio.h

#include "alarm_radio.h"

#include <Arduino.h>
#include <time.h>

#include "alarm_clock.h"
#include "core/alerts.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/display.h"
#include "services/audio.h"

namespace alarm_radio {

static constexpr time_t MIN_VALID_TIME = 1735689600;
static constexpr uint32_t MAX_RING_MS = 60UL * 60UL * 1000UL;  // сам замолкает через час

static volatile bool s_ringing = false;
static volatile bool s_stopRequested = false;

void stop() { s_stopRequested = true; }
bool ringing() { return s_ringing; }

// Число из настройки в диапазоне, иначе def.
static int number(const String& s, int lo, int hi, int def) {
    const int v = s.toInt();
    return s.length() > 0 && v >= lo && v <= hi ? v : def;
}

static void taskBody(void*) {
    int lastRungKey = -1;        // день и минута последнего звонка: один раз в минуту
    uint32_t startMs = 0;
    int32_t startEncoder = 0;
    uint32_t startClicks = 0, startLong = 0;
    int targetVol = 12, lastVol = -1;
    int briFrom = 8, briTo = 200;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        const settings::Config cfg = settings::get();
        const state::Snapshot s = state::get();

        if (!s_ringing) {
            s_stopRequested = false;
            const time_t now = time(nullptr);
            struct tm t;
            if (now < MIN_VALID_TIME || localtime_r(&now, &t) == nullptr) continue;
            const uint16_t minute = static_cast<uint16_t>(t.tm_hour * 60 + t.tm_min);
            const int key = t.tm_yday * 1440 + minute;
            const alarm_clock::Rule rule = alarm_clock::parse(cfg.alarm.c_str(), cfg.alarmDays.c_str());
            if (key == lastRungKey || !alarm_clock::shouldRing(rule, t.tm_wday, minute)) continue;

            lastRungKey = key;
            s_ringing = true;
            startMs = millis();
            startEncoder = s.encoderCount;
            startClicks = s.clicks;
            startLong = s.longPresses;
            targetVol = number(cfg.volume, 1, 21, 12);
            briFrom = number(cfg.nightBri, 1, 255, 8);
            briTo = number(cfg.bri, 1, 255, 200);
            lastVol = 1;
            audio::setVolumeTemporary(1);
            const int station = number(cfg.alarmStation, 1, audio::stationCount(), 1);
            audio::radioPlay(station - 1);
            display::setBrightness(static_cast<uint8_t>(briFrom));
            Serial.printf("Будильник: %02d:%02d, станция %d\n", t.tm_hour, t.tm_min, station);
            if (!s.wifiConnected) {
                alerts::post("%s", i18n::t("⏰ Будильник: нет интернета, вместо радио будет сигнал",
                                           "⏰ Alarm: no internet, a beep instead of the radio"));
            }
            continue;
        }

        // Звонит: растим громкость и яркость, ждём, когда выключат.
        const uint32_t elapsed = millis() - startMs;
        const bool touched = s.encoderCount != startEncoder || s.clicks != startClicks ||
                             s.longPresses != startLong;
        if (touched || s_stopRequested || elapsed >= MAX_RING_MS) {
            s_ringing = false;
            audio::radioStop();
            audio::setVolumeTemporary(targetVol);  // обычная громкость для следующего раза
            display::setBrightness(static_cast<uint8_t>(briTo));
            Serial.printf("Будильник: выключен (%s)\n",
                          touched ? "энкодер" : s_stopRequested ? "команда" : "прошёл час");
            continue;
        }
        // Радио не заиграло за 20 с (нет интернета, станция молчит) —
        // будим сигналом: обычная громкость, «пи-пи-пи» каждые 5 с.
        if (elapsed > 20000 && s.sound == state::SoundMode::Idle) {
            if (lastVol != targetVol) {
                lastVol = targetVol;
                audio::setVolumeTemporary(targetVol);
            }
            if ((elapsed / 1000) % 5 == 0) audio::beep();
            display::setBrightness(static_cast<uint8_t>(alarm_clock::ramp(briFrom, briTo, elapsed)));
            continue;
        }
        if (s.sound == state::SoundMode::Speaking) continue;  // идёт сигнал — громкость не трогаем
        const int vol = alarm_clock::ramp(1, targetVol, elapsed);
        if (vol != lastVol) {
            lastVol = vol;
            audio::setVolumeTemporary(vol);
        }
        display::setBrightness(static_cast<uint8_t>(alarm_clock::ramp(briFrom, briTo, elapsed)));
    }
}

void start() {
    // Ядро 0, приоритет 1: раз в секунду смотрит на часы.
    xTaskCreatePinnedToCore(taskBody, "alarm", 3072, nullptr, 1, nullptr, 0);
}

}  // namespace alarm_radio
