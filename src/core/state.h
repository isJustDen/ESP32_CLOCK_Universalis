// =============================================================================
//  state — общее состояние устройства: последние показания и органы управления
// =============================================================================
//  Что делает:
//    Хранит одну структуру Snapshot: показания датчиков, оценку воздуха,
//    радиацию, положение тумблеров и счётчик энкодера. Задачи датчиков
//    и ввода пишут сюда, экран и (позже) Telegram и веб — читают.
//
//  Почему так:
//    - Задачи FreeRTOS работают одновременно, возможно на разных ядрах.
//      Если одна пишет структуру, а другая в тот же момент читает, можно
//      получить половину старых и половину новых данных. Поэтому доступ
//      только через мьютекс: get() отдаёт копию целиком, modify() меняет
//      под замком.
//    - Копия около килобайта, копировать раз в секунду дёшево. Читатель
//      работает со своей копией и никого не держит.
//    - Экрану не нужно знать про датчики, датчикам — про экран: они
//      связаны только через эту структуру.
//
//  С чем связан:
//    core/sensor_task, core/input_task, services/net_task (пишут),
//    ui/screens (читают).
//
//  Как проверить:
//    Экран «Датчики» показывает те же числа, что и лог sensor_task.
// =============================================================================
#pragma once

#include <math.h>
#include <stdint.h>

#include "air_quality.h"
#include "net_data.h"

namespace state {

// Что сейчас делает звук.
enum class SoundMode : uint8_t {
    Idle,       // тишина
    Radio,      // играет радио
    Listening,  // микрофон слушает вопрос
    Thinking,   // запись ушла на сервер, ждём ответ
    Speaking,   // играет ответ сервера
};

struct Snapshot {
    // --- Воздух ---
    air_quality::Readings air;     // CO2, PM2.5, VOC, NOx, T, RH (NAN = нет данных)
    float pm1 = NAN;
    float pm10 = NAN;
    air_quality::Result airResult; // итог «хорошо / умеренно / плохо» и совет

    // --- Радиация, мкР/ч ---
    float radDynamic = NAN;        // быстрое значение (окно до 123 с)
    float radStatic = NAN;         // спокойное значение (окно 500 с)
    float radBaseline = NAN;       // собственный фон за сутки (NAN первый час)
    float radThreshold = NAN;      // текущий порог тревоги
    bool radAlarm = false;
    bool closeWindowHint = false;  // «можно закрывать окно» (10 минут после подсказки)
    bool radTubeOk = true;         // счётчик работает; false — трубка молчит 15 мин или
                                   // (если hasRadsens = false) пропал сам модуль
    float rtcDriftSPerDay = NAN;   // уход DS3231 за сутки, с (+ спешит), NAN — ещё не измерен
    bool rtcDriftRough = false;    // замер короче недели: оценка грубая

    // --- Какие модули ответили при последней попытке ---
    bool hasScd40 = false;
    bool hasSgp41 = false;
    bool hasSps30 = false;
    bool hasRadsens = false;
    bool hasRtc = false;
    bool hasExpander = false;
    bool rtcTimeValid = false;     // время в DS3231 верное

    // --- Органы управления ---
    int32_t encoderCount = 0;      // сумма щелчков с момента включения
    bool encoderPressed = false;
    uint32_t clicks = 0;           // сколько было коротких нажатий
    uint32_t longPresses = 0;      // и долгих
    bool camSwitchOn = false;      // тумблер «камера»: true = разрешена
    bool micSwitchOn = false;      // тумблер «микрофон»: true = разрешён
    bool usbPower = true;          // есть питание от USB (вход USB_DET)

    // --- Сеть (services/net_task) ---
    bool wifiConfigured = false;   // имя сети задано в настройках
    bool wifiConnected = false;
    int wifiRssi = 0;              // уровень сигнала, дБм (-50 отлично, -80 плохо)
    char ip[16] = "";
    bool apActive = false;         // плата раздаёт свою сеть для первой настройки
    char apSsid[24] = "";
    char apPass[12] = "";
    bool timeSynced = false;       // время получено из интернета
    net_data::Weather weather;
    net_data::Forecast forecast;   // прогноз: сутки по 3 часа и 4 дня
    net_data::OutdoorAir outdoor;  // воздух на улице (раз в час)
    net_data::Currency currency;
    net_data::Crypto crypto;
    uint32_t weatherAtMs = 0;      // millis() последнего удачного обновления, 0 = не было
    uint32_t currencyAtMs = 0;
    uint32_t cryptoAtMs = 0;
    char netError[96] = "";        // последняя ошибка сети (для экрана и лога)
    uint32_t cmcDay = 0;           // запросов к CoinMarketCap за сутки (UTC)
    uint32_t cmcMonth = 0;         // и за месяц: у ключа есть месячный лимит
    bool tgTokenBad = false;       // Telegram не принимает токен: тревоги не уходят
    uint32_t tgDropped = 0;        // сообщений, которые Telegram не принял (с включения)

    // --- Звук (services/audio, services/voice) ---
    SoundMode sound = SoundMode::Idle;
    int radioIndex = -1;           // номер станции, -1 = радио выключено
    char radioName[32] = "";
    char streamInfo[24] = "";
    char otaStatus[64] = "";
    bool away = false;             // режим «нет дома» (настройка away)       // обновление с GitHub: «Есть v2.1», «Запись 40%»      // формат и битрейт потока: «MP3 128 кбит/с»
    char streamTitle[64] = "";     // что сейчас играет (если станция сообщает)
    int volume = 10;               // 0..21
    char voiceHeard[96] = "";      // последняя распознанная фраза
    char reminderText[112] = "";   // последнее сработавшее напоминание (services/reminders)
    uint32_t reminderSeq = 0;      // +1 при каждой сработке: экран показывает новое
    char voiceReply[160] = "";     // последний ответ (или ошибка голоса)
};

// Создать мьютекс. Вызвать один раз в setup() до запуска задач.
void begin();

// Копия всего состояния.
Snapshot get();

// Низкоуровневый доступ для modify(). Напрямую не использовать.
void lock();
void unlock();
Snapshot& unsafeRef();

// Изменить состояние под замком. Пример:
//   state::modify([&](state::Snapshot& s) { s.encoderCount += step; });
// Внутри лямбды — только быстрые действия, без I2C и без delay().
template <typename F>
void modify(F&& change) {
    lock();
    change(unsafeRef());
    unlock();
}

}  // namespace state
