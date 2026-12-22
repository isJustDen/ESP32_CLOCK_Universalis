// telegram_data.cpp — описание модуля в telegram_data.h

#include "telegram_data.h"

#include <stdio.h>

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
        // Места больше нет: остальные не подтверждаем (lastUpdateId не двигаем),
        // Telegram пришлёт их в следующем опросе. Иначе команды сверх 8 терялись.
        if (n >= MAX_MESSAGES) {
            break;
        }
        const int64_t id = upd["update_id"] | (int64_t)0;
        if (id > lastUpdateId) {
            lastUpdateId = id;
        }
        JsonObjectConst msg = upd["message"];
        const char* text = msg["text"];
        if (msg.isNull() || text == nullptr) {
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
    // Текст собирают через snprintf: при обрезке последняя русская буква или
    // смайлик могли остаться половиной, а на неправильный UTF-8 Telegram
    // отвечает 400. Поэтому неполный хвост отбрасываем.
    doc["text"] = JsonString(text, utf8SafeLength(text));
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

size_t buildPhotoHead(int64_t chatId, const char* caption, char* out, size_t outSize) {
    // Подпись — простой текст формы, экранировать не нужно; только
    // ограничиваем длину (Telegram принимает до 1024 символов).
    const int n = snprintf(out, outSize,
                           "--" TELEGRAM_PHOTO_BOUNDARY "\r\n"
                           "Content-Disposition: form-data; name=\"chat_id\"\r\n\r\n"
                           "%lld\r\n"
                           "--" TELEGRAM_PHOTO_BOUNDARY "\r\n"
                           "Content-Disposition: form-data; name=\"caption\"\r\n\r\n"
                           "%.900s\r\n"
                           "--" TELEGRAM_PHOTO_BOUNDARY "\r\n"
                           "Content-Disposition: form-data; name=\"photo\"; filename=\"photo.jpg\"\r\n"
                           "Content-Type: image/jpeg\r\n\r\n",
                           (long long)chatId, caption != nullptr ? caption : "");
    if (n <= 0 || static_cast<size_t>(n) >= outSize) {
        return 0;
    }
    return static_cast<size_t>(n);
}

const char* photoTail() { return "\r\n--" TELEGRAM_PHOTO_BOUNDARY "--\r\n"; }

size_t utf8SafeLength(const char* text) {
    const size_t len = strlen(text);
    // Назад до начала последней буквы: продолжения выглядят как 10xxxxxx.
    size_t start = len;
    while (start > 0 && len - start < 4) {
        --start;
        const uint8_t c = static_cast<uint8_t>(text[start]);
        if ((c & 0xC0) == 0x80) continue;
        const size_t need = c < 0x80 ? 1 : (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : 4;
        return len - start < need ? start : len;
    }
    return len;
}

void trimUtf8(char* text) { text[utf8SafeLength(text)] = '\0'; }

SendVerdict sendVerdict(int httpCode) {
    if (httpCode == 200) return SendVerdict::Ok;
    if (httpCode == 401 || httpCode == 404) return SendVerdict::BadToken;
    if (httpCode <= 0 || httpCode == 429 || httpCode >= 500) return SendVerdict::Retry;
    return SendVerdict::Drop;
}

uint32_t parseRetryAfter(const char* json, size_t len) {
    JsonDocument doc;
    if (deserializeJson(doc, json, len)) return 0;
    return doc["parameters"]["retry_after"] | 0u;
}

bool isLocalIPv4(uint8_t a, uint8_t b) {
    return a == 10 ||                          // 10.0.0.0/8
           (a == 172 && b >= 16 && b <= 31) || // 172.16.0.0/12
           (a == 192 && b == 168) ||           // 192.168.0.0/16
           (a == 100 && b >= 64 && b <= 127);  // 100.64.0.0/10: Tailscale и подобные VPN
}

int32_t parseDuration(const char* text) {
    if (text == nullptr) return -1;
    while (*text == ' ') ++text;
    if (strcmp(text, "off") == 0 || strcmp(text, "0") == 0) return 0;
    int32_t n = 0;
    int digits = 0;
    while (*text >= '0' && *text <= '9' && digits < 5) {
        n = n * 10 + (*text++ - '0');
        ++digits;
    }
    if (digits == 0 || n == 0) return -1;
    int32_t unit = 3600;  // без буквы — часы
    if (*text == 'm' || *text == 'M') { unit = 60; ++text; }
    else if (*text == 'h' || *text == 'H') { unit = 3600; ++text; }
    else if (*text == 'd' || *text == 'D') { unit = 86400; ++text; }
    while (*text == ' ') ++text;
    if (*text != '\0') return -1;
    const int64_t s = static_cast<int64_t>(n) * unit;
    return s > 7 * 86400 ? 7 * 86400 : static_cast<int32_t>(s);
}

}  // namespace telegram_data
