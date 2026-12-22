// sensor_task.cpp — описание модуля в sensor_task.h

#include "sensor_task.h"

#include <Arduino.h>

#include "air_quality.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/i2c_bus.h"
#include "drivers/radsens.h"
#include "drivers/rtc_ds3231.h"
#include "drivers/scd40.h"
#include "drivers/sgp41.h"
#include "drivers/sps30.h"
#include "core/alerts.h"
#include "core/i18n.h"
#include "pins.h"
#include "airing.h"
#include "radiation_alarm.h"
#include "presence.h"
#include "services/telegram_task.h"
#include "threshold_alert.h"
#include <Preferences.h>
#include <esp_system.h>
#include <time.h>

namespace sensor_task {

using i18n::t;

static constexpr uint32_t PERIOD_MS = 1000;          // шаг опроса
static constexpr uint32_t RETRY_MS = 30000;          // повторный поиск датчика
static constexpr uint32_t STALE_MS = 30000;          // через сколько данные «протухли»
static constexpr uint32_t LOG_PERIOD_MS = 60000;     // сводка в лог

// Один датчик: найден ли, когда пробовали найти, когда были свежие данные.
struct Slot {
    const char* name;
    bool (*beginFn)();
    bool present = false;
    uint32_t lastTryMs = 0;
    uint32_t lastDataMs = 0;
};

static Slot scdSlot{"SCD40", scd40::begin};
static Slot sgpSlot{"SGP41", sgp41::begin};
static Slot spsSlot{"SPS30", sps30::begin};
static Slot radSlot{"RadSens", radsens::begin};

// Пробует найти датчик, если его нет и с прошлой попытки прошло RETRY_MS.
static void ensure(Slot& slot, uint32_t now, bool first) {
    if (slot.present) {
        return;
    }
    if (!first && now - slot.lastTryMs < RETRY_MS) {
        return;
    }
    slot.lastTryMs = now;
    slot.present = slot.beginFn();
    if (slot.present) {
        slot.lastDataMs = now;  // даём датчику время выдать первые данные
    }
}

// Датчик молчит дольше STALE_MS — считаем, что его отключили.
static bool stale(Slot& slot, uint32_t now) {
    if (!slot.present) {
        return true;
    }
    if (now - slot.lastDataMs > STALE_MS) {
        Serial.printf("%s: нет данных %lu с, ищем заново\n", slot.name,
                      (unsigned long)(STALE_MS / 1000));
        slot.present = false;
        slot.lastTryMs = now;
        return true;
    }
    return false;
}

static void printSummary(const state::Snapshot& s) {
    Serial.printf("Датчики: CO2 %.0f ppm, T %.1f C, RH %.0f %%, PM2.5 %.1f, VOC %.0f, NOx %.0f, "
                  "радиация %.1f мкР/ч (фон %.1f, порог %.1f%s). Воздух: %s, %s\n",
                  s.air.co2Ppm, s.air.temperatureC, s.air.humidityPct, s.air.pm25,
                  s.air.vocIndex, s.air.noxIndex, s.radDynamic, s.radBaseline, s.radThreshold,
                  s.radAlarm ? ", ТРЕВОГА" : "", air_quality::levelName(s.airResult.overall),
                  s.airResult.advice);
}

// --- Питание -------------------------------------------------------------------
// USB_DET (GPIO3) — делитель от VBUS: 1 = есть питание от USB.
// Пока аккумулятора нет, при пропадании USB плата просто выключается,
// и сообщение «питание пропало» отправить некому. Зато после включения
// PowerWatch пишет причину перезапуска: «включение питания» = свет
// выключали. С аккумулятором заработает и сообщение о пропадании.
class PowerWatch {
public:
    PowerWatch() {
        pinMode(pins::USB_DET, INPUT);
        usb_ = digitalRead(pins::USB_DET) == HIGH;
        alerts::info(t("ℹ️ AegisDesk включился. Причина: %s", "ℹ️ AegisDesk started. Reason: %s"), resetReasonText());
    }

    // Раз в секунду. Смена состояния должна продержаться 3 с (дребезг разъёма).
    void update(uint32_t now) {
        const bool usb = digitalRead(pins::USB_DET) == HIGH;
        if (usb == usb_) {
            changingSince_ = 0;
            return;
        }
        if (changingSince_ == 0) {
            changingSince_ = now == 0 ? 1 : now;
            return;
        }
        if (now - changingSince_ < 3000) {
            return;
        }
        usb_ = usb;
        changingSince_ = 0;
        if (usb_) {
            alerts::post("%s", t("🔌 Питание от сети восстановлено", "🔌 Mains power is back"));
        } else {
            alerts::post("%s", t("🔋 Пропало питание от сети, работаю от аккумулятора",
                                 "🔋 Mains power lost, running on battery"));
        }
    }

    bool usb() const { return usb_; }

private:
    static const char* resetReasonText() {
        switch (esp_reset_reason()) {
            case ESP_RST_POWERON:  return t("включение питания (свет выключали или подключили USB)",
                                            "power-on (power was off or USB plugged in)");
            case ESP_RST_SW:       return t("перезагрузка командой", "restart by command");
            case ESP_RST_PANIC:    return t("сбой программы (смотри лог)", "program crash (see the log)");
            case ESP_RST_INT_WDT:
            case ESP_RST_TASK_WDT:
            case ESP_RST_WDT:      return t("сторожевой таймер (программа зависла)", "watchdog (program hung)");
            case ESP_RST_BROWNOUT: return t("просадка питания (слабый блок питания или кабель)",
                                            "brownout (weak power supply or cable)");
            case ESP_RST_EXT:      return t("кнопка сброса", "reset button");
            default:               return t("другая", "other");
        }
    }

    bool usb_ = true;
    uint32_t changingSince_ = 0;
};

// --- Фон радиации переживает перезагрузку ------------------------------------------
// Раз в час фон пишется в NVS (раздел настроек, ключи «rad»). После включения,
// как только известно время, он берётся обратно, если ему меньше суток.
// Иначе после отключения света первый час порог был бы грубым (30 мкР/ч).
// Пороги тревог из настроек. Пусто или чушь — значение по умолчанию,
// за пределами разумного — обрезаем (опечатка не должна выключить тревогу).
struct Thresholds {
    float co2;
    float pm;
    float radMin;
};

static float settingOr(const String& v, float def, float lo, float hi) {
    if (v.length() == 0) return def;
    const float x = v.toFloat();
    if (x <= 0.0f) return def;
    return x < lo ? lo : (x > hi ? hi : x);
}

static Thresholds readThresholds(const settings::Config& cfg) {
    return Thresholds{settingOr(cfg.co2Warn, 1200.0f, 600.0f, 5000.0f),
                      settingOr(cfg.pmWarn, 35.0f, 5.0f, 500.0f),
                      settingOr(cfg.radMin, 30.0f, 15.0f, 200.0f)};
}

static constexpr time_t MIN_VALID_TIME = 1735689600;   // 2025 год
static constexpr uint32_t BASELINE_SAVE_MS = 3600UL * 1000UL;
static constexpr time_t BASELINE_MAX_AGE_S = 24 * 3600;

static void baselineSave(const radiation::Baseline& b) {
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME || isnan(b.value())) return;
    Preferences p;
    if (!p.begin("rad", false)) return;
    p.putFloat("mean", b.mean());
    p.putUInt("ms", b.collectedMs());
    p.putUInt("t", static_cast<uint32_t>(now));
    p.end();
}

// true — восстановили (или решили, что нечего), больше не пытаться.
static bool baselineLoad(radiation::Baseline& b) {
    const time_t now = time(nullptr);
    if (now < MIN_VALID_TIME) return false;  // ждём время
    Preferences p;
    if (!p.begin("rad", true)) return true;  // ещё ни разу не сохраняли
    const float mean = p.getFloat("mean", NAN);
    const uint32_t ms = p.getUInt("ms", 0);
    const time_t saved = static_cast<time_t>(p.getUInt("t", 0));
    p.end();
    if (saved > 0 && now - saved < BASELINE_MAX_AGE_S && now >= saved && b.restore(mean, ms)) {
        Serial.printf("Радиация: фон %.1f мкР/ч взят из памяти (сохранён %ld мин назад)\n", mean,
                      (long)((now - saved) / 60));
    }
    return true;
}

// --- Калибровка CO₂ по запросу (бот, веб, монитор порта) --------------------------
static volatile uint16_t s_co2CalTarget = 0;  // 0 — запроса нет

void requestCo2Calibration(uint16_t targetPpm) { s_co2CalTarget = targetPpm; }

// Выполняется в задаче датчиков: SCD40 трогает только она.
static void serviceCo2(bool present, uint32_t measuringMs, int& ascApplied) {
    if (!present) {
        ascApplied = -1;  // датчик перезапустится — настройку применим снова
        s_co2CalTarget = 0;
        return;
    }
    const int ascWanted = settings::get().co2Asc == "0" ? 0 : 1;
    if (ascApplied != ascWanted) {
        // Считаем применённым и при отказе датчика: иначе каждую секунду
        // SCD40 останавливался бы и перезапускался (ни одного замера CO₂,
        // шина I2C занята). Повторим после перезапуска датчика или смены настройки.
        if (!scd40::setAutoCalibration(ascWanted == 1)) {
            Serial.println("CO₂: датчик не принял настройку автокалибровки");
        }
        ascApplied = ascWanted;
    }
    const uint16_t target = s_co2CalTarget;
    if (target == 0) return;
    s_co2CalTarget = 0;
    if (measuringMs < 3UL * 60UL * 1000UL) {
        alerts::post(t("CO₂: калибровка не сделана — датчик должен мерить 3 минуты на свежем "
                       "воздухе, прошло %lu с. Повтори позже.",
                       "CO₂: not calibrated — the sensor must measure fresh air for 3 minutes, "
                       "only %lu s passed. Try again later."),
                     (unsigned long)(measuringMs / 1000));
        return;
    }
    int corr = 0;
    if (scd40::calibrate(target, corr)) {
        alerts::post(t("✅ CO₂ откалиброван на %u ppm, поправка %+d ppm.",
                       "✅ CO₂ calibrated to %u ppm, correction %+d ppm."), target, corr);
    } else {
        alerts::post("%s", t("CO₂: датчик отказал в калибровке. Подожди 3 минуты и повтори.",
                             "CO₂: the sensor refused to calibrate. Wait 3 minutes and retry."));
    }
}

static void taskBody(void*) {
    // DS3231 ищем один раз: время нужно только при старте.
    const bool rtcOk = rtc_ds3231::begin();
    const bool rtcValid = rtc_ds3231::timeValid();

    uint32_t now = millis();
    ensure(scdSlot, now, true);
    ensure(sgpSlot, now, true);
    ensure(spsSlot, now, true);
    ensure(radSlot, now, true);

    // Последние значения каждого датчика (живут между итерациями,
    // потому что SCD40 даёт данные раз в 5 с, а мы крутимся раз в 1 с).
    scd40::Data scd;
    sgp41::Data sgp;
    sps30::Data sps;
    radsens::Data rad;

    radiation::Alarm alarm;
    radiation::Baseline baseline;
    radiation::TubeWatch tube;
    radiation::ModuleWatch radModule;
    bool radWasPresent = radSlot.present;
    airing::Watch airingWatch;
    uint32_t closeHintUntilMs = 0;  // 0 — подсказки на экране нет
    // Тревоги по воздуху: выше порога 5 минут подряд, отбой ниже второго порога.
    // CO₂ 1200/1000 ppm (ТЗ: выше 1200 — плохо), PM2.5 35/25 мкг/м³ (ВОЗ: 35 — плохо).
    threshold_alert::Alert co2Alert(1200.0f, 1000.0f);
    threshold_alert::Alert pmAlert(35.0f, 25.0f);
    // Пороги можно сменить с экрана и в вебе (co2warn, pmwarn, radmin):
    // перечитываем, когда меняются настройки.
    // UINT32_MAX — «ещё не читали»: settings::version() после загрузки равна 0,
    // и с начальным 0 сохранённые пороги и «нет дома» не применялись до первой
    // правки любой настройки (разбор 15.12).
    uint32_t thresholdsVersion = UINT32_MAX;
    bool away = false;
    presence::Watch presenceWatch;
    PowerWatch power;
    uint32_t lastLogMs = millis();
    int ascApplied = -1;
    uint32_t scdSinceMs = millis();  // с какого момента SCD40 непрерывно мерит
    bool scdWasPresent = false;
    bool baselineLoaded = false;
    uint32_t lastBaselineSaveMs = millis();

    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(PERIOD_MS));
        now = millis();

        radiation::ModuleEvent radEvent = radiation::ModuleEvent::None;

        // Опрос целиком под замком шины: камера не начнёт запуск посреди него.
        {
        i2c_bus::Guard bus;
        ensure(scdSlot, now, false);
        ensure(sgpSlot, now, false);
        ensure(spsSlot, now, false);
        ensure(radSlot, now, false);

        // --- Опрос ---
        if (scdSlot.present && scd40::poll(scd)) scdSlot.lastDataMs = now;
        if (stale(scdSlot, now)) scd = scd40::Data{};

        // SGP41 — каждую секунду, с температурой и влажностью от SCD40.
        if (sgpSlot.present && sgp41::update(scd.temperatureC, scd.humidityPct, sgp)) {
            sgpSlot.lastDataMs = now;
        }
        if (stale(sgpSlot, now)) sgp = sgp41::Data{};

        if (spsSlot.present && sps30::poll(sps)) spsSlot.lastDataMs = now;
        if (stale(spsSlot, now)) sps = sps30::Data{};

        rad.pulses = 0;
        const bool radData = radSlot.present && radsens::read(rad);
        if (radData) radSlot.lastDataMs = now;
        if (stale(radSlot, now)) rad = radsens::Data{};
        radEvent = radModule.update(now, radSlot.present, radData);
        if (scdSlot.present && !scdWasPresent) scdSinceMs = now;
        scdWasPresent = scdSlot.present;
        serviceCo2(scdSlot.present, now - scdSinceMs, ascApplied);
        }  // замок шины снят

        // --- Пороги тревог и «нет дома» из настроек ---
        if (settings::version() != thresholdsVersion) {
            thresholdsVersion = settings::version();
            const settings::Config cfg = settings::get();
            const Thresholds th = readThresholds(cfg);
            // Отбой чуть ниже порога, чтобы тревога не мигала на границе.
            co2Alert.setThresholds(th.co2, th.co2 - 200.0f);
            pmAlert.setThresholds(th.pm, th.pm * 0.7f);
            alarm.setMinThreshold(th.radMin);
            const bool nowAway = cfg.away == "1";
            if (nowAway && !away) presenceWatch.reset();
            away = nowAway;
            state::modify([&](state::Snapshot& s) { s.away = nowAway; });
        }

        // --- Радиация: сам модуль на связи? ---
        // Без модуля тревога и сторож трубки молчат: решать не по чему.
        // Об этом говорим срочным сообщением, а не только в лог (пачка 22.12, A1).
        if (radSlot.present && !radWasPresent) {
            // Пока модуля не было, время шло: отсчёты «15 минут без импульсов»
            // и «3 минуты подряд» начинаем заново.
            tube.reset(now);
            alarm.dataGap();
        }
        radWasPresent = radSlot.present;
        if (radEvent == radiation::ModuleEvent::Lost) {
            alerts::post("%s%s", t("⚠️ Счётчик Гейгера не отвечает по I2C, радиация не контролируется. "
                                   "Проверь провода RadSens.",
                                   "⚠️ The Geiger counter does not answer on I2C, radiation is not monitored. "
                                   "Check the RadSens wiring."),
                         alarm.active() ? t(" Тревога не снята, датчик пропал.",
                                            " The alarm is still on, the sensor is gone.")
                                        : "");
        } else if (radEvent == radiation::ModuleEvent::Returned) {
            alerts::post("%s", t("✅ Счётчик Гейгера снова на связи, радиация контролируется",
                                 "✅ The Geiger counter is back, radiation is monitored"));
        }

        // --- Радиация: тревога и собственный фон ---
        const radiation::Event ev = alarm.update(now, rad.dynamicUrh, baseline.value());
        // Во время тревоги фон не учим, иначе загрязнение поднимет порог.
        if (!alarm.active()) {
            baseline.add(rad.staticUrh, PERIOD_MS);
        }
        if (!baselineLoaded) {
            baselineLoaded = baselineLoad(baseline);
        }
        if (now - lastBaselineSaveMs >= BASELINE_SAVE_MS) {
            lastBaselineSaveMs = now;
            baselineSave(baseline);
        }
        const float threshold = alarm.threshold(baseline.value());
        if (ev == radiation::Event::AlarmStarted) {
            alerts::post(t("☢️ РАДИАЦИЯ: %.1f мкР/ч, выше порога %.1f уже 3 минуты. "
                           "Уйти из помещения, проверить источник.",
                           "☢️ RADIATION: %.1f µR/h, above the %.1f threshold for 3 minutes. "
                           "Leave the room, check the source."),
                          rad.dynamicUrh, threshold);
            if (away) telegram_task::requestPhoto();
        } else if (ev == radiation::Event::AlarmCleared) {
            alerts::post(t("✅ Радиация: норма восстановлена, %.1f мкР/ч", "✅ Radiation back to normal, %.1f µR/h"),
                         rad.dynamicUrh);
        }

        // Трубка: плата отвечает, а импульсов 15 минут нет — трубка не считает,
        // и тревога не сработала бы. Одно сообщение при отказе и одно при возврате.
        if (radSlot.present) {
            const radiation::TubeEvent te = tube.update(now, rad.pulses);
            if (te == radiation::TubeEvent::Failed) {
                alerts::post("%s", t("⚠️ Счётчик Гейгера: 15 минут ни одного импульса. Трубка или её питание "
                                     "неисправны — радиационная тревога не сработает. Проверь RadSens.",
                                     "⚠️ Geiger counter: no pulses for 15 minutes. The tube or its high voltage "
                                     "has failed, so the radiation alarm cannot fire. Check the RadSens."));
            } else if (te == radiation::TubeEvent::Recovered) {
                alerts::post("%s", t("✅ Счётчик Гейгера снова считает импульсы", "✅ Geiger counter is counting again"));
            }
        }

        // --- Оценка воздуха ---
        air_quality::Readings air;
        air.co2Ppm = scd.co2Ppm;
        air.temperatureC = scd.temperatureC;
        air.humidityPct = scd.humidityPct;
        air.pm25 = sps.pm25;
        air.vocIndex = sgp.vocIndex;
        air.noxIndex = sgp.noxIndex;
        const air_quality::Result result = air_quality::evaluate(air);

        const threshold_alert::Event co2Ev = co2Alert.update(now, air.co2Ppm);
        // Воздух на улице (OpenWeatherMap, раз в час): в смог проветривать коротко.
        const state::Snapshot prev = state::get();
        const bool smog = prev.outdoor.valid && (prev.outdoor.pm25 > 35.0f || prev.outdoor.aqi >= 4);
        if (co2Ev == threshold_alert::Event::Started && smog) {
            alerts::info(t("⚠️ CO₂ %.0f ppm уже 5 минут. На улице грязно (PM2.5 %.0f мкг/м³): "
                           "проветри коротко, 3–5 минут.",
                           "⚠️ CO₂ %.0f ppm for 5 minutes. The outdoor air is dirty (PM2.5 %.0f µg/m³): "
                           "air the room briefly, 3–5 minutes."),
                         air.co2Ppm, prev.outdoor.pm25);
        } else if (co2Ev == threshold_alert::Event::Started) {
            alerts::info(t("⚠️ CO₂ %.0f ppm уже 5 минут. Проветрить.", "⚠️ CO₂ %.0f ppm for 5 minutes. Air the room."),
                         air.co2Ppm);
        }
        if (co2Ev == threshold_alert::Event::Started && away) {
            telegram_task::requestPhoto();
        } else if (co2Ev == threshold_alert::Event::Cleared) {
            alerts::info(t("✅ CO₂ в норме: %.0f ppm", "✅ CO₂ is normal: %.0f ppm"), air.co2Ppm);
        }
        const threshold_alert::Event pmEv = pmAlert.update(now, air.pm25);
        if (pmEv == threshold_alert::Event::Started) {
            alerts::info(t("⚠️ Пыль PM2.5 %.0f мкг/м³ уже 5 минут. Закрыть окно, включить очиститель.",
                           "⚠️ Dust PM2.5 %.0f µg/m³ for 5 minutes. Close the window, turn on the purifier."),
                         air.pm25);
            if (away) telegram_task::requestPhoto();
        } else if (pmEv == threshold_alert::Event::Cleared) {
            alerts::info(t("✅ Пыль в норме: PM2.5 %.0f мкг/м³", "✅ Dust is normal: PM2.5 %.0f µg/m³"), air.pm25);
        }
        // «Нет дома»: CO₂ растёт — похоже, в комнате кто-то есть.
        if (away && presenceWatch.update(now, air.co2Ppm)) {
            alerts::post(t("🚪 Нет дома, а CO₂ вырос на %.0f ppm за полчаса (сейчас %.0f): похоже, в комнате "
                           "кто-то есть.",
                           "🚪 Away mode, but CO₂ rose by %.0f ppm in half an hour (now %.0f): someone seems "
                           "to be in the room."),
                         presenceWatch.lastRise(), air.co2Ppm);
            telegram_task::requestPhoto();
        }
        // Проветривание: подсказать, когда закрыть окно.
        if (airingWatch.update(now, air.co2Ppm, air.temperatureC) == airing::Event::CanClose) {
            closeHintUntilMs = now + 10UL * 60UL * 1000UL;
            alerts::info(t("🪟 Можно закрывать окно: CO₂ %.0f ppm, комната остыла на %.1f °C",
                           "🪟 You can close the window: CO₂ %.0f ppm, the room cooled by %.1f °C"),
                         air.co2Ppm, airingWatch.tempDrop());
        }
        if (closeHintUntilMs != 0 && static_cast<int32_t>(now - closeHintUntilMs) >= 0) closeHintUntilMs = 0;
        power.update(now);

        state::modify([&](state::Snapshot& s) {
            s.air = air;
            s.pm1 = sps.pm1;
            s.pm10 = sps.pm10;
            s.airResult = result;
            s.radDynamic = rad.dynamicUrh;
            s.radStatic = rad.staticUrh;
            s.radBaseline = baseline.value();
            s.radThreshold = threshold;
            s.radAlarm = alarm.active();
            // Модуль был и пропал — это тоже «не в порядке», а не «всё хорошо».
            s.radTubeOk = !radModule.seen() || (radSlot.present && tube.ok());
            s.closeWindowHint = closeHintUntilMs != 0;
            s.hasScd40 = scdSlot.present;
            s.hasSgp41 = sgpSlot.present;
            s.hasSps30 = spsSlot.present;
            s.hasRadsens = radSlot.present;
            s.hasRtc = rtcOk;
            s.usbPower = power.usb();
            s.rtcTimeValid = rtcValid;
        });

        if (now - lastLogMs >= LOG_PERIOD_MS) {
            lastLogMs = now;
            printSummary(state::get());
        }
    }
}

void start() {
    // Ядро 0: интерфейс живёт на ядре 1. Приоритет 3 — выше loop() (1),
    // ниже задачи ввода (4), которой важна быстрая реакция.
    xTaskCreatePinnedToCore(taskBody, "sensors", 6144, nullptr, 3, nullptr, 0);
}

}  // namespace sensor_task
