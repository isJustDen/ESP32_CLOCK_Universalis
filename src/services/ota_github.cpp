// ota_github.cpp — описание модуля в ota_github.h

#include "ota_github.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <NetworkClientSecure.h>
#include <WiFi.h>

#include "core/alerts.h"
#include "fw_version.h"
#include "core/i18n.h"
#include "core/settings.h"
#include "core/state.h"
#include "services/audio.h"
#include "services/restart.h"
#include "services/rollback.h"

namespace ota_github {

using i18n::t;

static volatile bool s_busy = false;
static bool s_available = false;
static char s_remote[32] = "";
static bool s_notify = false;  // итог проверки — в Telegram

static void setStatus(const char* text) {
    state::modify([&](state::Snapshot& s) { snprintf(s.otaStatus, sizeof(s.otaStatus), "%s", text); });
    Serial.printf("Обновление с GitHub: %s\n", text);
}

static String baseUrl() {
    String base = settings::get().otaUrl;
    base.trim();
    if (base.length() == 0) base = DEFAULT_BASE;
    while (base.endsWith("/")) base.remove(base.length() - 1);
    return base;
}

// Только HTTPS: прошивка по открытому HTTP подменяется кем угодно в сети.
static bool httpsOnly(const String& url) {
    if (url.startsWith("https://")) return true;
    setStatus(t("Адрес обновления должен начинаться с https://", "Update address must start with https://"));
    return false;
}

static void checkTask(void*) {
    char msg[96];
    s_remote[0] = '\0';  // старый ответ не должен пережить неудачную проверку
    const String url = baseUrl() + "/version.txt";
    if (httpsOnly(url)) {
        NetworkClientSecure client;
        client.useBuiltinCACertBundle();  // встроенный набор корневых сертификатов
        HTTPClient http;
        http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);  // GitHub шлёт на CDN
        http.setTimeout(15000);
        int code = -1;
        if (http.begin(client, url)) {
            code = http.GET();
            if (code == HTTP_CODE_OK) {
                String v = http.getString();
                v.trim();
                snprintf(s_remote, sizeof(s_remote), "%s", v.c_str());
            }
            http.end();
        }
        // Сравниваем по порядку версий, а не «не совпадает»: иначе своя сборка
        // новее релиза предлагала бы откат на старую прошивку (разбор 15.12).
        const fw_version::Offer offer =
            (code == HTTP_CODE_OK && s_remote[0] != '\0') ? fw_version::offer(AEGIS_VERSION, s_remote)
                                                          : fw_version::Offer::BadRemote;
        s_available = offer == fw_version::Offer::Newer || offer == fw_version::Offer::Unknown;
        if (code != HTTP_CODE_OK || s_remote[0] == '\0') {
            snprintf(msg, sizeof(msg), t("Не удалось проверить (код %d)", "Check failed (code %d)"), code);
        } else if (offer == fw_version::Offer::BadRemote) {
            snprintf(msg, sizeof(msg), "%s", t("На сервере не версия — адрес обновления неверный?",
                                               "The server did not return a version — wrong update address?"));
        } else if (offer == fw_version::Offer::Same) {
            snprintf(msg, sizeof(msg), t("Установлена последняя: %s", "Up to date: %s"), AEGIS_VERSION);
        } else if (offer == fw_version::Offer::Older) {
            snprintf(msg, sizeof(msg), t("Установлена %s — новее релиза %s", "Installed %s is newer than release %s"),
                     AEGIS_VERSION, s_remote);
        } else {
            snprintf(msg, sizeof(msg), t("Есть %s (сейчас %s)", "%s available (now %s)"), s_remote, AEGIS_VERSION);
        }
        setStatus(msg);
        if (s_notify) {
            alerts::post("%s%s", msg, s_available ? t(". Установить: /fwupdate install", ". Install: /fwupdate install") : "");
        }
    }
    s_busy = false;
    vTaskDelete(nullptr);
}

static void installTask(void*) {
    const String url = baseUrl() + "/firmware.bin";
    if (httpsOnly(url)) {
        char msg[96];
        snprintf(msg, sizeof(msg), t("Скачиваю %s...", "Downloading %s..."), s_remote);
        setStatus(msg);
        audio::radioStop();  // радио и запись во флеш вместе — лишняя нагрузка
        vTaskDelay(pdMS_TO_TICKS(500));

        NetworkClientSecure client;
        client.useBuiltinCACertBundle();
        client.setTimeout(20);
        HTTPUpdate updater(20000);
        updater.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
        updater.rebootOnUpdate(false);  // перезагрузимся сами, сначала сообщим
        updater.onProgress([](int done, int total) {
            static int lastPct = -1;
            const int pct = total > 0 ? done * 100 / total : 0;
            if (pct / 5 != lastPct / 5) {
                lastPct = pct;
                char m[48];
                snprintf(m, sizeof(m), t("Запись прошивки: %d%%", "Writing firmware: %d%%"), pct);
                state::modify([&](state::Snapshot& s) { snprintf(s.otaStatus, sizeof(s.otaStatus), "%s", m); });
            }
        });
        const HTTPUpdateResult r = updater.update(client, url);
        if (r == HTTP_UPDATE_OK) {
            setStatus(t("Готово, перезагружаюсь", "Done, restarting"));
            alerts::info(t("Прошивка обновлена до %s, перезагрузка", "Firmware updated to %s, restarting"), s_remote);
            vTaskDelay(pdMS_TO_TICKS(5000));  // дать боту отправить сообщение
            rollback::expectNewFirmware();
            restart::now();
        } else {
            snprintf(msg, sizeof(msg), t("Ошибка: %s. Осталась старая", "Error: %s. Old firmware kept"),
                     updater.getLastErrorString().c_str());
            setStatus(msg);
            alerts::info("%s", msg);
        }
    }
    s_busy = false;
    vTaskDelete(nullptr);
}

static bool startTask(TaskFunction_t fn, const char* name) {
    if (s_busy) return false;
    if (WiFi.status() != WL_CONNECTED) {
        setStatus(t("Нет Wi-Fi", "No Wi-Fi"));
        return false;
    }
    s_busy = true;
    // TLS требует большой стек. Ядро 0, низкий приоритет.
    if (xTaskCreatePinnedToCore(fn, name, 12288, nullptr, 1, nullptr, 0) != pdPASS) {
        s_busy = false;
        return false;
    }
    return true;
}

bool check(bool notify) {
    s_notify = notify;
    if (!startTask(checkTask, "otacheck")) return false;
    setStatus(t("Проверяю...", "Checking..."));
    return true;
}

bool install() {
    if (!s_available) return false;
    return startTask(installTask, "otainst");
}

bool updateAvailable() { return s_available; }

bool busy() { return s_busy; }

}  // namespace ota_github
