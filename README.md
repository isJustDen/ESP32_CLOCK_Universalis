# AegisDesk v2

Настольная станция на ESP32-S3-N16R8 с камерой: часы, климат (CO2, VOC/NOx, пыль), радиационный фон, погода и финансы, тач-интерфейс на LVGL, Telegram, голосовой ассистент, камера.

Это развитие проекта ESP32_CLOCK_Universalis (v1). Код v1 лежит в [`legacy/v1/`](legacy/v1/) как справочник для переноса логики; его последнее состояние помечено тегом `v1-final`.

## Сборка

VS Code + PlatformIO. Открыть корень репозитория, нажать Build. Прошивка через USB-C с CH343, лог Serial через USB-C «OTG» (GPIO43 занят дисплеем). Инструкции к этапам: [проверка платы](docs/stage1_board_check.md), [дисплей, тач, LVGL](docs/stage2_display.md), [датчики, энкодер, русский текст](docs/stage3_sensors.md), [Wi‑Fi, погода, курсы, крипта](docs/stage4_network.md), [Telegram и веб-настройки](docs/stage5_telegram_web.md).

## Структура

```
platformio.ini        настройки сборки под ESP32-S3 N16R8 (ядро Arduino 3.x, pioarduino)
partitions.csv        разделы флеш 16 МБ (черновик)
include/pins.h        все номера пинов в одном месте
include/lv_conf.h     настройки LVGL
src/main.cpp          точка входа: запускает модули по порядку
src/core/             общее: сведения о плате, состояние (state), настройки (NVS), команды монитора, задачи датчиков и ввода
src/drivers/          работа с железом: I2C, дисплей и тач, SCD40, SGP41, SPS30, RadSens, DS3231, PCF8574
src/services/         сеть: Wi‑Fi, время NTP, погода, курсы, крипта, Telegram-бот, веб-страницы
src/ui/               связка с LVGL (lvgl_port), русские шрифты (fonts), экраны
lib/aegis_logic/      чистая логика без Arduino: оценка воздуха, тревога по радиации, энкодер, разбор ответов API
assets/fonts/         шрифт Montserrat с кириллицей (лицензия OFL), вшит в прошивку
test/                 тесты логики (Unity): pio test -e aegisdesk на плате, -e native на ПК (нужен gcc)
docs/                 объяснения: совместимость с v1, инструкции к этапам
legacy/v1/            код v1 без изменений, удалим после этапа 3
```

Позже появятся `server/` (Python: голос, музыка), `hardware/` (схема, BOM), `case/` (корпус).

## Правила кода

- В начале каждого модуля комментарий на русском: что делает, почему так, с чем связан, как проверить.
- Номера пинов только из `include/pins.h`.
- Никаких `delay()` в рабочем коде: таймеры на `millis()` или задачи FreeRTOS.
- Ключи и пароли не попадают в git (правило `**/secrets.h` лежит в `.gitignore` папок `src`, `include`, `legacy/v1`: корневой `.gitignore` PlatformIO перезаписывает; в v2 настройки хранятся в NVS).

## Документы

- ТЗ и архитектура: https://claude.ai/artifact/3G7Qx84cbAyM7MiKL3dN2P
- Принципиальная схема (ред. A): https://claude.ai/artifact/KvzhXGkSHZHD6mt1P697k1
- Совместимость с v1: [docs/v1_compatibility.md](docs/v1_compatibility.md)
