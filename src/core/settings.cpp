// settings.cpp — описание модуля в settings.h

#include "settings.h"

#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <string.h>
#include <time.h>

#include "core/alerts.h"
#include "core/i18n.h"

// secrets.h необязателен: если его нет, настройки задаются командами.
#if __has_include("secrets.h")
#include "secrets.h"
#define AEGIS_HAS_SECRETS 1
#endif

namespace settings {

static constexpr const char* NVS_NAMESPACE = "cfg";
static constexpr const char* DEFAULT_TZ = "<+05>-5";  // UTC+5

// Имя в командах -> ключ в NVS (ключи NVS не длиннее 15 символов).
struct Field {
    const char* name;
    String Config::*member;
    bool secret;  // в лог — только первые символы
};

static const Field FIELDS[] = {
    {"ssid", &Config::wifiSsid, false},
    {"pass", &Config::wifiPass, true},
    {"owm", &Config::owmKey, true},
    {"city", &Config::city, false},
    {"cmc", &Config::cmcKey, true},
    {"tz", &Config::tz, false},
    {"tg", &Config::tgToken, true},
    {"chat", &Config::tgChat, false},
    {"report", &Config::report, false},
    {"webpass", &Config::webPass, true},
    {"voice", &Config::voice, false},
    {"vkey", &Config::voiceKey, true},
    // Сертификат не тайна, но он длинный: «секретный», чтобы не печатать целиком.
    {"vca", &Config::voiceCa, true},
    {"vol", &Config::volume, false},
    {"radio", &Config::radio, false},
    {"wake", &Config::wake, false},
    {"wakecut", &Config::wakeCut, false},
    {"night", &Config::night, false},
    {"nightbri", &Config::nightBri, false},
    {"bri", &Config::bri, false},
    {"leds", &Config::leds, false},
    {"ledbri", &Config::ledBri, false},
    {"co2asc", &Config::co2Asc, false},
    {"quiet", &Config::quiet, false},
    {"alarm", &Config::alarm, false},
    {"alarmdays", &Config::alarmDays, false},
    {"alarmst", &Config::alarmStation, false},
    {"lang", &Config::lang, false},
    {"cam", &Config::cam, false},
    {"mic", &Config::mic, false},
    {"dim", &Config::dim, false},
    {"dimbri", &Config::dimBri, false},
    {"co2warn", &Config::co2Warn, false},
    {"pmwarn", &Config::pmWarn, false},
    {"radmin", &Config::radMin, false},
    {"away", &Config::away, false},
    {"ota", &Config::otaUrl, false},
};

static Config s_config;
static uint32_t s_version = 0;
static uint32_t s_webPassVersion = 0;
static SemaphoreHandle_t s_mutex = nullptr;

static void applyTimezone(const String& tz) {
    setenv("TZ", tz.length() > 0 ? tz.c_str() : DEFAULT_TZ, 1);
    tzset();
}

void begin() {
    s_mutex = xSemaphoreCreateMutex();

    Preferences prefs;
    prefs.begin(NVS_NAMESPACE, false);
    const bool empty = !prefs.isKey("ssid") && !prefs.isKey("tz");

#ifdef AEGIS_HAS_SECRETS
    if (empty) {
        // Первый запуск: переносим значения из secrets.h (формат v1).
        prefs.putString("ssid", WIFI_SSID);
        prefs.putString("pass", WIFI_PASSWORD);
        prefs.putString("owm", OPENWEATHER_API_KEY);
        prefs.putString("city", CITY_NAME);
        prefs.putString("cmc", COINMARKETCAP_API_KEY);
        Serial.println("Настройки: первый запуск, значения взяты из secrets.h");
    }
#else
    if (empty) {
        Serial.println("Настройки: пусто. Задай Wi-Fi командами set ssid ... / set pass ...");
    }
#endif

    for (const Field& f : FIELDS) {
        s_config.*(f.member) = prefs.getString(f.name, "");
    }
    prefs.end();

    if (s_config.tz.length() == 0) {
        s_config.tz = DEFAULT_TZ;
    }
    applyTimezone(s_config.tz);
    printMasked();
}

Config get() {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    Config copy = s_config;
    xSemaphoreGive(s_mutex);
    return copy;
}

bool set(const String& name, const String& value) {
    for (const Field& f : FIELDS) {
        if (name != f.name) {
            continue;
        }
        Preferences prefs;
        prefs.begin(NVS_NAMESPACE, false);
        prefs.putString(f.name, value);
        prefs.end();

        xSemaphoreTake(s_mutex, portMAX_DELAY);
        const bool changed = s_config.*(f.member) != value;
        if (changed && name == "webpass") s_webPassVersion++;
        // Пустой пояс = пояс по умолчанию и в памяти: иначе net_task передал бы
        // в configTzTime пустую строку, и часы ушли бы на UTC (разбор 15.12).
        s_config.*(f.member) = (name == "tz" && value.length() == 0) ? String(DEFAULT_TZ) : value;
        s_version++;
        xSemaphoreGive(s_mutex);

        if (name == "tz") {
            applyTimezone(value);
        }
        if (changed && name == "ota") {
            // Отсюда часы берут прошивку. Кто сменил адрес, может подсунуть
            // свою — хозяин должен узнать сразу, даже если сменил не он.
            alerts::post(i18n::t("⚠️ Изменён адрес обновления прошивки: %.120s. Если это не ты — смени пароль "
                                 "страницы и очисти настройку ota.",
                                 "⚠️ The firmware update address was changed: %.120s. If it was not you, change "
                                 "the page password and clear the ota setting."),
                         value.length() > 0 ? value.c_str() : i18n::t("релизы GitHub", "GitHub releases"));
        }
        return true;
    }
    return false;
}

bool acceptable(const String& name, const String& value, const char*& why) {
    why = "";
    if (name == "webpass" && value.length() > 0 && value.length() < WEBPASS_MIN) {
        why = "пароль страницы — не короче 8 символов";
        return false;
    }
    return true;
}

uint32_t version() {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const uint32_t v = s_version;
    xSemaphoreGive(s_mutex);
    return v;
}

uint32_t webPassVersion() {
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    const uint32_t v = s_webPassVersion;
    xSemaphoreGive(s_mutex);
    return v;
}

void printMasked() {
    const Config c = get();
    Serial.println("Настройки:");
    for (const Field& f : FIELDS) {
        const String& v = c.*(f.member);
        if (v.length() == 0) {
            Serial.printf("  %-7s (не задано)\n", f.name);
        } else if (f.secret && (strcmp(f.name, "pass") == 0 || strcmp(f.name, "webpass") == 0 ||
                                 strcmp(f.name, "vkey") == 0)) {
            Serial.printf("  %-7s *** (%u симв.)\n", f.name, v.length());  // пароль не показываем совсем
        } else if (f.secret) {
            // Только 3 первых символа и длина: достаточно, чтобы узнать «свой» ключ.
            Serial.printf("  %-7s %.3s*** (%u симв.)\n", f.name, v.c_str(), v.length());
        } else {
            Serial.printf("  %-7s %s\n", f.name, v.c_str());
        }
    }
}

}  // namespace settings

namespace settings {

static constexpr int FIELD_COUNT = sizeof(FIELDS) / sizeof(FIELDS[0]);

int fieldCount() { return FIELD_COUNT; }

const char* fieldName(int i) { return (i >= 0 && i < FIELD_COUNT) ? FIELDS[i].name : ""; }

bool fieldSecret(int i) { return i >= 0 && i < FIELD_COUNT && FIELDS[i].secret; }

String fieldValue(int i) {
    if (i < 0 || i >= FIELD_COUNT) {
        return String();
    }
    const Config c = get();
    return c.*(FIELDS[i].member);
}

}  // namespace settings
