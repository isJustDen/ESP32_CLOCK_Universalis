// =============================================================================
//  settings — настройки устройства в памяти NVS: Wi-Fi, ключи API, город, пояс
// =============================================================================
//  Что делает:
//    Хранит настройки во флеш-памяти ESP32 (раздел nvs) и отдаёт их задачам.
//    Настройки переживают перезагрузку и перепрошивку.
//
//  Как задать настройки (любой способ):
//    1. Через монитор порта (USB-OTG), команды — см. core/serial_console.h:
//         set ssid МояСеть
//         set pass пароль
//         set owm  ключ_OpenWeatherMap
//         set city Petropavlovsk,KZ
//         set cmc  ключ_CoinMarketCap
//         set tz   <+05>-5
//         set tg   токен_бота_от_BotFather
//         set chat 123456789        (id твоего чата, бот подскажет)
//         set report 9              (сводка в 9:00; пусто — не слать)
//         set webpass пароль        (веб-страница настроек)
//    3. На веб-странице http://aegisdesk.local (services/web_server.h).
//    2. Файлом include/secrets.h (его нет в git): при первом запуске,
//       когда NVS пустая, значения берутся оттуда. Подходит secrets.h из v1:
//       скопируй legacy/v1/src/secrets.h в include/secrets.h.
//
//  Почему так:
//    - В v1 пароль и ключи были вшиты в код (secrets.h). Сменить Wi-Fi =
//      перепрошить. Теперь меняются командой, без сборки.
//    - Ключи в git не попадают никогда: secrets.h в .gitignore, а в лог
//      печатаются только первые 3 символа ключа, пароль не печатается (команда show).
//    - Часовой пояс — строка POSIX TZ. По умолчанию «<+05>-5» (UTC+5,
//      Казахстан с 2024 года). Знак в POSIX обратный: «-5» значит UTC+5.
//
//  С чем связан:
//    services/net_task (Wi-Fi, ключи), core/serial_console (команды),
//    ui (часы по местному времени через TZ).
//
//  Как проверить:
//    В мониторе: «show» — видно, что задано. После «set ...» и «reboot»
//    значение сохраняется.
// =============================================================================
#pragma once

#include <Arduino.h>

namespace settings {

struct Config {
    String wifiSsid;
    String wifiPass;
    String owmKey;     // OpenWeatherMap
    String city;       // для погоды: «Petropavlovsk,KZ» или «Петропавловск»
    String cmcKey;     // CoinMarketCap
    String tz;         // POSIX TZ
    String tgToken;    // токен Telegram-бота от @BotFather
    String tgChat;     // id чата, которому бот отвечает и шлёт тревоги
    String report;     // час ежедневной сводки 0..23, пусто = не слать
    String webPass;    // пароль веб-страницы настроек (логин admin)
    String voice;      // адрес сервера голоса: http://192.168.1.10:8765, пусто = голоса нет
    String voiceKey;   // общий ключ с сервером голоса (чтобы чужие не пользовались)
    String volume;     // громкость 0..21
    String radio;      // свои радиостанции «Имя|адрес;Имя|адрес», пусто = встроенный список
    String wake;       // слово-активатор: «0» = выключен, пусто = включён
    String wakeCut;    // порог своей модели слова 0.5..0.99, пусто = 0.90
    String night;      // ночной интервал «23-7», пусто = без ночного режима
    String nightBri;   // яркость ночью 1..255, пусто = 8
    String bri;        // яркость днём 1..255, пусто = 200
};

// Прочитать настройки из NVS (при пустой NVS — из secrets.h, если он есть)
// и применить часовой пояс. Вызвать в setup() до запуска задач.
void begin();

// Копия всех настроек.
Config get();

// Изменить одну настройку по короткому имени
// (ssid, pass, owm, city, cmc, tz, tg, chat, report, webpass)
// и сохранить в NVS. false — неизвестное имя.
bool set(const String& name, const String& value);

// Счётчик изменений: задача сети сравнивает его со своим и понимает,
// что настройки поменялись (переподключиться к Wi-Fi, обновить погоду).
uint32_t version();

// Напечатать настройки в Serial; пароль и ключи — только первые символы.
void printMasked();

// Список настроек для веб-страницы: имя, секретная ли, текущее значение.
int fieldCount();
const char* fieldName(int i);
bool fieldSecret(int i);
String fieldValue(int i);

}  // namespace settings
