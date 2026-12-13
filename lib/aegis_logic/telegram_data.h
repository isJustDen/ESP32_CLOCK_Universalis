// =============================================================================
//  telegram_data — разбор ответов Telegram Bot API и сборка запросов
// =============================================================================
//  Что делает:
//    parseUpdates — достаёт из ответа getUpdates новые сообщения:
//      номер обновления, чат, текст.
//    buildSendMessage — собирает тело запроса sendMessage (JSON) с
//      правильным экранированием кавычек и переводов строк.
//    commandOf — выделяет команду: «/status@AegisBot extra» -> «status».
//
//  Почему так:
//    - Отдельно от сети, чтобы проверить тестами на примерах ответов.
//    - Из ответа берём только нужные поля (фильтр ArduinoJson): ответ
//      с фото или длинным текстом не съест память.
//    - chat id бывает больше 2^31 (у групп отрицательный и длинный),
//      поэтому int64_t.
//
//  С чем связан:
//    src/services/telegram_task.
//
//  Как проверить:
//    test/test_telegram_data.
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace telegram_data {

struct Message {
    int64_t updateId = 0;
    int64_t chatId = 0;
    char text[96] = "";
    char fromName[32] = "";  // имя отправителя (для лога о чужих чатах)
};

constexpr int MAX_MESSAGES = 8;

// Разобрать ответ getUpdates. Возвращает число сообщений (0..MAX_MESSAGES)
// или -1 при ошибке. lastUpdateId получает наибольший update_id из ответа,
// даже если в обновлении не было текста (чтобы не получать его снова).
int parseUpdates(const char* json, size_t len, Message* out, int64_t& lastUpdateId);

// Собрать JSON для sendMessage. Возвращает длину или 0, если не влезло.
size_t buildSendMessage(int64_t chatId, const char* text, char* out, size_t outSize);

// Команда из текста без «/» и без «@имя_бота», в нижнем регистре (латиница).
// «привет» (не команда) -> пустая строка.
void commandOf(const char* text, char* out, size_t outSize);

// --- sendPhoto: снимок уходит как форма multipart/form-data -------------------
// Тело запроса = photoHead + байты JPEG + photoTail. Граница одна и та же
// в заголовке Content-Type ("multipart/form-data; boundary=" PHOTO_BOUNDARY).
#define TELEGRAM_PHOTO_BOUNDARY "AegisDeskPhotoBoundary7MA4YWxk"

// Начало тела: chat_id, подпись (может быть пустой) и заголовок файла.
// Возвращает длину или 0, если не влезло.
size_t buildPhotoHead(int64_t chatId, const char* caption, char* out, size_t outSize);

// Конец тела после байтов JPEG.
const char* photoTail();

// --- Доступ к видео ------------------------------------------------------------
// Адрес из домашней сети или VPN: 10/8, 172.16/12, 192.168/16, 100.64/10.
// Нужны только первые два числа адреса.
bool isLocalIPv4(uint8_t a, uint8_t b);

// Срок для /mute: «8h», «30m», «2d», «8» (часы), «off»/«0» -> 0.
// Секунды, -1 — не понял. Не больше 7 суток.
int32_t parseDuration(const char* text);

}  // namespace telegram_data
