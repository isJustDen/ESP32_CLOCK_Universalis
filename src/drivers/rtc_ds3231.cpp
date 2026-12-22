// rtc_ds3231.cpp — описание модуля в rtc_ds3231.h
//
// Работаем с регистрами DS3231 напрямую, без библиотеки: нужно всего
// 7 регистров времени, регистр состояния и температура. Библиотека RTClib
// тянула за собой Adafruit BusIO и SPI и ломала сборку тестов.
//
// Карта регистров (datasheet DS3231):
//   0x00 секунды, 0x01 минуты, 0x02 часы, 0x03 день недели,
//   0x04 число, 0x05 месяц, 0x06 год (00..99) — всё в двоично-десятичном коде (BCD)
//   0x0F состояние: бит 7 OSF = генератор останавливался (время потеряно)
//   0x11 температура, целая часть (со знаком), 0x12 биты 7..6 = четверти градуса

#include "rtc_ds3231.h"

#include <Arduino.h>
#include <Wire.h>
#include <sys/time.h>

#include "i2c_bus.h"

namespace rtc_ds3231 {

static constexpr uint8_t ADDR = 0x68;
static constexpr uint8_t REG_TIME = 0x00;
static constexpr uint8_t REG_STATUS = 0x0F;
static constexpr uint8_t REG_TEMP = 0x11;
static constexpr uint8_t STATUS_OSF = 0x80;
static constexpr uint8_t HOUR_12H = 0x40;  // бит 6 регистра часов: 12-часовой режим

// Время раньше этой даты считаем мусором (DS3231 после сброса стоит на 2000 г.).
static constexpr uint32_t MIN_VALID_UNIX = 1735689600UL;  // 2025-01-01 00:00 UTC

static bool present = false;
static bool valid = false;

// BCD: в каждом полубайте одна десятичная цифра, 0x59 = 59.
static uint8_t fromBcd(uint8_t v) { return static_cast<uint8_t>((v >> 4) * 10 + (v & 0x0F)); }
static uint8_t toBcd(uint8_t v) { return static_cast<uint8_t>(((v / 10) << 4) | (v % 10)); }

static bool readRegs(uint8_t reg, uint8_t* buf, uint8_t len) {
    i2c_bus::Guard g;  // замок шины: см. i2c_bus.h
    Wire.beginTransmission(ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) {  // false: без STOP, сразу чтение
        return false;
    }
    if (Wire.requestFrom(ADDR, len) != len) {
        return false;
    }
    for (uint8_t i = 0; i < len; ++i) {
        buf[i] = static_cast<uint8_t>(Wire.read());
    }
    return true;
}

static bool writeRegs(uint8_t reg, const uint8_t* buf, uint8_t len) {
    i2c_bus::Guard g;
    Wire.beginTransmission(ADDR);
    Wire.write(reg);
    Wire.write(buf, len);
    return Wire.endTransmission() == 0;
}

// Дней от 1970-01-01 до даты (алгоритм Howard Hinnant «days_from_civil»).
static int32_t daysFromCivil(int32_t y, uint32_t m, uint32_t d) {
    y -= m <= 2;
    const int32_t era = (y >= 0 ? y : y - 399) / 400;
    const uint32_t yoe = static_cast<uint32_t>(y - era * 400);
    const uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int32_t>(doe) - 719468;
}

// 7 регистров времени -> Unix (UTC). false — время не выставлено или часы
// стоят в 12-часовом режиме (бит 6 часов): мы всегда пишем 24-часовой, значит
// его выставил кто-то другой, и по маске 0x3F часы прочитались бы неверно.
static bool decodeTime(const uint8_t* r, int64_t& out) {
    if (r[2] & HOUR_12H) return false;
    out = static_cast<int64_t>(daysFromCivil(2000 + fromBcd(r[6]), fromBcd(r[5] & 0x1F), fromBcd(r[4] & 0x3F))) *
              86400 +
          fromBcd(r[2] & 0x3F) * 3600 + fromBcd(r[1] & 0x7F) * 60 + fromBcd(r[0] & 0x7F);
    return out >= MIN_VALID_UNIX;
}

bool begin() {
    uint8_t status = 0;
    if (!readRegs(REG_STATUS, &status, 1)) {
        Serial.println("DS3231: не отвечает");
        return false;
    }
    present = true;

    if (status & STATUS_OSF) {
        Serial.println("DS3231: время потеряно (батарейка?), ждём время из интернета");
        valid = false;
        return true;
    }

    uint8_t r[7];
    if (!readRegs(REG_TIME, r, sizeof(r))) {
        Serial.println("DS3231: ошибка чтения времени");
        return true;
    }
    int64_t unixTime = 0;
    if (!decodeTime(r, unixTime)) {
        Serial.println("DS3231: время не выставлено, ждём время из интернета");
        valid = false;
        return true;
    }

    // Выставляем системные часы ESP32.
    timeval tv = {};
    tv.tv_sec = static_cast<time_t>(unixTime);
    settimeofday(&tv, nullptr);
    valid = true;

    struct tm u;
    gmtime_r(&tv.tv_sec, &u);
    Serial.printf("DS3231: время %04d-%02d-%02d %02d:%02d:%02d UTC\n",
                  u.tm_year + 1900, u.tm_mon + 1, u.tm_mday, u.tm_hour, u.tm_min, u.tm_sec);
    return true;
}

static int64_t systemUs() {
    timeval tv;
    gettimeofday(&tv, nullptr);
    return static_cast<int64_t>(tv.tv_sec) * 1000000 + tv.tv_usec;
}

bool timeValid() {
    return valid;
}

bool saveSystemTime() {
    if (!present) {
        return false;
    }
    if (time(nullptr) < static_cast<time_t>(MIN_VALID_UNIX)) {
        return false;  // системное время само ещё не выставлено
    }
    // Запись регистра секунд запускает секунду DS3231 с нуля. Поэтому пишем
    // ровно в начале секунды: иначе DS3231 сразу отставал бы на 0..1 с, и это
    // отставание выглядело бы как уход часов.
    // Ждём без замка шины (датчики работают), замок берём за 20 мс до срока.
    time_t now = 0;
    bool locked = false;
    for (int attempt = 0; attempt < 5 && !locked; ++attempt) {
        timeval tv;
        gettimeofday(&tv, nullptr);
        const int32_t leftMs = static_cast<int32_t>((1000000 - tv.tv_usec) / 1000);
        if (leftMs > 20) vTaskDelay(pdMS_TO_TICKS(leftMs - 20));
        i2c_bus::lock();
        gettimeofday(&tv, nullptr);
        if (tv.tv_usec < 900000) {  // замок ждали долго, начало секунды пропустили
            i2c_bus::unlock();
            continue;
        }
        delayMicroseconds(1000000 - tv.tv_usec);
        now = tv.tv_sec + 1;
        locked = true;
    }
    if (!locked) {
        Serial.println("DS3231: шина занята, время запишем в следующий раз");
        return false;
    }
    struct tm t;
    gmtime_r(&now, &t);
    const uint8_t r[7] = {
        toBcd(static_cast<uint8_t>(t.tm_sec)),
        toBcd(static_cast<uint8_t>(t.tm_min)),
        toBcd(static_cast<uint8_t>(t.tm_hour)),            // бит 6 = 0: 24-часовой режим
        static_cast<uint8_t>(t.tm_wday == 0 ? 7 : t.tm_wday),  // 1..7, нам не нужен
        toBcd(static_cast<uint8_t>(t.tm_mday)),
        toBcd(static_cast<uint8_t>(t.tm_mon + 1)),
        toBcd(static_cast<uint8_t>(t.tm_year - 100)),      // tm_year считает от 1900
    };
    const bool written = writeRegs(REG_TIME, r, sizeof(r));
    i2c_bus::unlock();
    if (!written) {
        return false;
    }
    // Сбросить флаг «время потеряно».
    uint8_t status = 0;
    if (readRegs(REG_STATUS, &status, 1)) {
        status = static_cast<uint8_t>(status & ~STATUS_OSF);
        writeRegs(REG_STATUS, &status, 1);
    }
    valid = true;
    return true;
}

Offset readOffset(int64_t& rtcMinusSystemMs) {
    if (!present) return Offset::Busy;
    if (!valid) return Offset::Invalid;
    // DS3231 отдаёт только целые секунды. Чтобы узнать доли, ловим момент,
    // когда секунда сменилась: в этот миг время DS3231 ровно целое.
    for (int attempt = 0; attempt < 3; ++attempt) {
        uint8_t first = 0;
        if (!readRegs(REG_TIME, &first, 1)) return Offset::Busy;
        int64_t prevUs = systemUs();
        const uint32_t startMs = millis();
        while (millis() - startMs < 1500) {
            vTaskDelay(pdMS_TO_TICKS(5));
            uint8_t sec = 0;
            if (!readRegs(REG_TIME, &sec, 1)) return Offset::Busy;
            const int64_t nowUs = systemUs();
            if (sec == first) {
                prevUs = nowUs;
                continue;
            }
            // Секунда сменилась где-то между двумя чтениями. Если между ними
            // прошло много (шину держала камера), момент неточный — ещё раз.
            if (nowUs - prevUs > 40000) break;
            uint8_t r[7];
            int64_t rtc = 0;
            if (!readRegs(REG_TIME, r, sizeof(r))) return Offset::Busy;
            if (systemUs() - nowUs > 500000) break;  // секунда могла уйти дальше
            if (!decodeTime(r, rtc)) return Offset::Invalid;
            rtcMinusSystemMs = rtc * 1000 - (prevUs + nowUs) / 2000;
            return Offset::Ok;
        }
    }
    return Offset::Busy;
}

float temperature() {
    uint8_t r[2];
    if (!present || !readRegs(REG_TEMP, r, 2)) {
        return NAN;
    }
    return static_cast<int8_t>(r[0]) + (r[1] >> 6) * 0.25f;
}

}  // namespace rtc_ds3231
