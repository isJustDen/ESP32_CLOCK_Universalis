// rollback.cpp — описание модуля в rollback.h

#include "rollback.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_ota_ops.h>

#include "core/alerts.h"
#include "core/i18n.h"
#include "core/state.h"

// Ядро Arduino спрашивает эту функцию до setup(): true — «проверю сам, позже».
// extern "C": в ядре она объявлена на C, иначе осталась бы их заглушка.
extern "C" bool verifyRollbackLater() { return true; }

namespace rollback {

static constexpr uint32_t TRIAL_MS = 60UL * 1000UL;
static constexpr uint32_t TRIAL_NO_WIFI_MS = 5UL * 60UL * 1000UL;

static bool s_pending = false;  // эта прошивка ещё на испытании

// Отметка «поставили новую» в NVS: по ней прежняя прошивка после отката
// понимает, что запустилась не по своей воле.
static void setMark(bool on) {
    Preferences p;
    if (!p.begin("ota", false)) return;
    if (on) p.putBool("trial", true);
    else p.remove("trial");
    p.end();
}

static bool mark() {
    Preferences p;
    if (!p.begin("ota", true)) return false;  // раздела ещё нет — обновлений не было
    const bool on = p.getBool("trial", false);
    p.end();
    return on;
}

void expectNewFirmware() { setMark(true); }

void check() {
    esp_ota_img_states_t st = ESP_OTA_IMG_UNDEFINED;
    s_pending = esp_ota_get_state_partition(esp_ota_get_running_partition(), &st) == ESP_OK &&
                st == ESP_OTA_IMG_PENDING_VERIFY;
    if (s_pending) {
        Serial.println("Прошивка: новая, на испытании");
        return;
    }
    if (mark()) {
        setMark(false);
        alerts::post("%s", i18n::t("⚠️ Новая прошивка не заработала, часы вернулись на прежнюю.",
                                   "⚠️ The new firmware did not work, the clock went back to the previous one."));
    }
}

void poll() {
    if (!s_pending) return;
    const uint32_t up = millis();
    if (up < TRIAL_MS || (up < TRIAL_NO_WIFI_MS && !state::get().wifiConnected)) return;
    s_pending = false;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        setMark(false);
        Serial.println("Прошивка: работает нормально, откат отменён");
    } else {
        Serial.println("Прошивка: не удалось отменить откат");
    }
}

}  // namespace rollback
