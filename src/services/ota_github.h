// =============================================================================
//  ota_github — обновление прошивки одной кнопкой из релизов GitHub
// =============================================================================
//  Что делает:
//    check()   — скачивает version.txt последнего релиза и сравнивает со
//                своей версией (AEGIS_VERSION). Итог — в state.otaStatus.
//    install() — скачивает firmware.bin того же релиза и пишет в свободный
//                раздел app0/app1, потом перезагрузка. Сбой — остаётся старая.
//    Обе работают в своей задаче: экран и бот не ждут.
//
//  Почему так:
//    - Релиз собирает GitHub Actions (.github/workflows/release.yml) при
//      метке vX.Y: прошивку не нужно собирать и загружать руками.
//    - Только HTTPS с проверкой сертификата (встроенный набор корневых).
//      Брать прошивку можно лишь по адресу из настройки ota, по умолчанию —
//      релизы репозитория проекта.
//    - Сначала проверка, потом установка вторым нажатием: случайное касание
//      не перепрошивает часы.
//    - Таблица разделов в релизе та же; если она менялась — только USB
//      (как и с /update).
//
//  С чем связан:
//    core/state (otaStatus), core/settings (ota), services/audio (радио
//    выключается перед записью), ui/pages/info.cpp, web_server, telegram.
//
//  Как проверить:
//    Telegram /fwupdate — «установлена последняя» или «есть vX».
//    /fwupdate install — скачает и перезагрузится (~1 мин).
// =============================================================================
#pragma once

// AEGIS_VERSION пишет tools/fw_version.py перед сборкой.
#if __has_include("aegis_version.h")
#include "aegis_version.h"
#endif
#ifndef AEGIS_VERSION
#define AEGIS_VERSION "dev"
#endif

namespace ota_github {

// Адрес по умолчанию: релизы проекта.
constexpr const char* DEFAULT_BASE =
    "https://github.com/isJustDen/ESP32_CLOCK_Universalis/releases/latest/download";

// Запустить проверку (не ждёт). false — уже идёт проверка или установка.
// notify — итог прислать в Telegram (команда /fwupdate).
bool check(bool notify = false);

// Запустить установку (не ждёт). Только после check(), нашедшей новую версию.
bool install();

// Есть ли новая версия по итогам последней проверки.
bool updateAvailable();

// Идёт ли сейчас проверка или установка.
bool busy();

}  // namespace ota_github
