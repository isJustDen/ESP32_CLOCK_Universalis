// telegram_data.cpp — описание модуля в telegram_data.h

#include "telegram_data.h"

#include <ArduinoJson.h>
#include <string.h>

namespace telegram_data {

static void copyText(char* dst, size_t size, const char* src) {
    strncpy(dst, src != nullptr ? src : "", size - 1);
    dst[size - 1] = '\0';
}

// Пример ответа:
// {"ok":true,"result":[{"update_id":123,"message":{"message_id":5,
//   "from":{"id":42,"first_name":"Den"},"chat":{"id":42,"type":"private"},
//   "date":1765580000,"text":"/status"}}]}
int parseUpdates(const char* json, size_t len, Message* out, int64_t& lastUpdateId) {
    // Фильтр: в памяти остаются только эти поля, остальное пропускается.
    JsonDocument filter;
    JsonObject f = filter["result"].add<JsonObject>();
    f["update_id"] = true;
    f["message"]["chat"]["id"] = true;
    f["message"]["text"] = true;
    f["message"]["from"]["first_name"] = true;

    JsonDocument doc;
    if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) {
        return -1;
    }
    // Поле "ok" фильтр отбросил: ошибку узнаём по отсутствию result
    // (при ошибке Telegram присылает {"ok":false,"description":...}).
    JsonArrayConst result = doc["result"];
    if (result.isNull()) {
        return -1;
    }

    int n = 0;
    for (JsonObjectConst upd : result) {
        const int64_t id = upd["update_id"] | (int64_t)0;
        if (id > lastUpdateId) {
            lastUpdateId = id;
        }
        JsonObjectConst msg = upd["message"];
        const char* text = msg["text"];
        if (msg.isNull() || text == nullptr || n >= MAX_MESSAGES) {
            continue;  // не текст (фото, стикер) — пропускаем, но update_id учли
        }
        Message& m = out[n++];
        m.updateId = id;
        m.chatId = msg["chat"]["id"] | (int64_t)0;
        copyText(m.text, sizeof(m.text), text);
        copyText(m.fromName, sizeof(m.fromName), msg["from"]["first_name"] | "");
    }
    return n;
}

size_t buildSendMessage(int64_t chatId, const char* text, char* out, size_t outSize) {
    JsonDocument doc;
    doc["chat_id"] = chatId;
    doc["text"] = text;
    // Без предпросмотра ссылок: сообщения короткие, превью только мешает.
    doc["link_preview_options"]["is_disabled"] = true;
    const size_t need = measureJson(doc);
    if (need + 1 > outSize) {
        return 0;
    }
    return serializeJson(doc, out, outSize);
}

void commandOf(const char* text, char* out, size_t outSize) {
    out[0] = '\0';
    if (text == nullptr || text[0] != '/' || outSize == 0) {
        return;
    }
    size_t n = 0;
    for (const char* p = text + 1; *p && *p != ' ' && *p != '@' && n + 1 < outSize; ++p) {
        char c = *p;
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        out[n++] = c;
    }
    out[n] = '\0';
}

}  // namespace telegram_data
