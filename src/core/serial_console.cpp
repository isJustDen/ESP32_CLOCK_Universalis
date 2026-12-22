// serial_console.cpp — описание модуля в serial_console.h

#include "serial_console.h"

#include <Arduino.h>
#include <time.h>

#include "core/sensor_task.h"
#include "core/settings.h"
#include "core/state.h"
#include "drivers/i2c_bus.h"
#include "services/net_task.h"
#include "services/restart.h"

namespace serial_console {

static String s_line;  // набираемая строка

static void printHelp() {
    Serial.println("Команды:");
    Serial.println("  show                  настройки (ключи скрыты)");
    Serial.println("  set <имя> <значение>  ssid, pass, owm, city, cmc, tz,");
    Serial.println("                        tg, chat, report, webpass, voice, vkey, vca, vol, radio, wake, wakecut, night, nightbri, bri, leds, ledbri,\n"
                   "                        co2asc, quiet, alarm, alarmdays, alarmst, lang, cam, mic, dim, dimbri, co2warn, pmwarn, radmin, away, ota");
    Serial.println("                        пример: set city Petropavlovsk,KZ");
    Serial.println("  status                Wi-Fi, время, свежесть данных");
    Serial.println("  refresh               обновить погоду, курсы, крипту сейчас");
    Serial.println("  scan                  скан шины I2C");
    Serial.println("  reboot                перезагрузка");
    Serial.println("  co2cal 420            калибровка CO₂: часы 3+ мин на свежем воздухе");
    Serial.println("  crash                 проверка отчёта о сбое: нарочно уронить прошивку");
}

// «12 мин назад» или «не было».
static void printAge(const char* name, uint32_t atMs) {
    if (atMs == 0) {
        Serial.printf("  %-8s не было\n", name);
    } else {
        Serial.printf("  %-8s %lu мин назад\n", name, (unsigned long)((millis() - atMs) / 60000));
    }
}

static void printStatus() {
    const state::Snapshot s = state::get();
    if (!s.wifiConfigured) {
        Serial.println("  Wi-Fi    не настроен (set ssid ..., set pass ...)");
    } else if (s.wifiConnected) {
        Serial.printf("  Wi-Fi    подключено, IP %s, сигнал %d дБм\n", s.ip, s.wifiRssi);
    } else {
        Serial.println("  Wi-Fi    нет связи");
    }

    const time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    Serial.printf("  Время    %02d.%02d.%04d %02d:%02d:%02d (%s)\n", t.tm_mday, t.tm_mon + 1,
                  t.tm_year + 1900, t.tm_hour, t.tm_min, t.tm_sec,
                  s.timeSynced ? "из интернета" : (s.rtcTimeValid ? "из DS3231" : "не выставлено"));

    printAge("погода", s.weatherAtMs);
    printAge("курсы", s.currencyAtMs);
    printAge("крипта", s.cryptoAtMs);
    if (s.netError[0] != '\0') {
        Serial.printf("  Ошибка   %s\n", s.netError);
    }
    Serial.printf("  Память   SRAM %lu КБ, PSRAM %lu КБ свободно\n",
                  (unsigned long)(ESP.getFreeHeap() / 1024),
                  (unsigned long)(ESP.getFreePsram() / 1024));
}

static void execute(String line) {
    line.trim();
    if (line.length() == 0) {
        return;
    }
    // Первое слово — команда, остальное — аргументы.
    const int sp = line.indexOf(' ');
    String cmd = sp < 0 ? line : line.substring(0, sp);
    String rest = sp < 0 ? String() : line.substring(sp + 1);
    cmd.toLowerCase();
    rest.trim();

    if (cmd == "help" || cmd == "?") {
        printHelp();
    } else if (cmd == "show") {
        settings::printMasked();
    } else if (cmd == "set") {
        const int sp2 = rest.indexOf(' ');
        String name = sp2 < 0 ? rest : rest.substring(0, sp2);
        String value = sp2 < 0 ? String() : rest.substring(sp2 + 1);
        name.toLowerCase();
        value.trim();
        const char* why = "";
        if (!settings::acceptable(name, value, why)) {
            Serial.printf("Не сохранено: %s\n", why);
        } else if (settings::set(name, value)) {
            Serial.printf("Сохранено: %s\n", name.c_str());
        } else {
            Serial.println("Не знаю такой настройки. Есть: ssid, pass, owm, city, cmc, tz, tg, chat, report, webpass, voice, vkey, vca, vol, radio, wake, wakecut, night, nightbri, bri, leds, ledbri, co2asc, quiet, alarm, alarmdays, alarmst, lang, cam, mic, dim, dimbri, co2warn, pmwarn, radmin, away, ota");
        }
    } else if (cmd == "status") {
        printStatus();
    } else if (cmd == "refresh") {
        net_task::requestRefresh();
        Serial.println("Обновляю данные...");
    } else if (cmd == "scan") {
        i2c_bus::scan();
    } else if (cmd == "reboot") {
        Serial.println("Перезагрузка...");
        Serial.flush();
        delay(200);
        restart::now();
    } else if (cmd == "co2cal") {
        const int ppm = rest.toInt();
        if (ppm < 380 || ppm > 2000) {
            Serial.println("Пример: co2cal 420 (часы 3+ минуты на улице или у открытого окна)");
        } else {
            sensor_task::requestCo2Calibration(static_cast<uint16_t>(ppm));
            Serial.println("Калибрую CO₂, результат через пару секунд");
        }
    } else if (cmd == "crash") {
        // Проверка crash_report: после перезагрузки в Telegram придёт
        // «перезагрузились после сбоя», задача loopTask.
        Serial.println("Нарочно роняю прошивку...");
        Serial.flush();
        abort();
    } else {
        Serial.printf("Неизвестная команда «%s». Набери help\n", cmd.c_str());
    }
}

void poll() {
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            if (s_line.length() > 0) {
                execute(s_line);
                s_line = "";
            }
        } else if (s_line.length() < 3500) {  // длинная строка — список радиостанций, сертификат
            s_line += c;
        }
    }
}

}  // namespace serial_console
