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

}  // namespace telegram_data
