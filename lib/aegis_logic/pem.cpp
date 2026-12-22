// pem.cpp — описание модуля в pem.h

#include "pem.h"

#include <string.h>

namespace pem {

static constexpr char BEGIN[] = "-----BEGIN CERTIFICATE-----";
static constexpr char END[] = "-----END CERTIFICATE-----";
static constexpr size_t MIN_BASE64 = 200;  // настоящий сертификат всегда длиннее

static bool isBase64(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' ||
           c == '=';
}

size_t normalizeCert(const char* in, char* out, size_t outSize) {
    if (in == nullptr || outSize == 0) return 0;
    out[0] = '\0';
    const char* p = strstr(in, BEGIN);
    p = p != nullptr ? p + strlen(BEGIN) : in;
    const char* stop = strstr(p, END);
    if (stop == nullptr) stop = p + strlen(p);

    size_t n = 0, chars = 0;
    auto put = [&](char c) {
        if (n + 1 < outSize) out[n] = c;
        ++n;
    };
    for (const char* s = BEGIN; *s; ++s) put(*s);
    for (; p < stop; ++p) {
        if (*p == ' ' || *p == '\r' || *p == '\n' || *p == '\t') continue;
        if (!isBase64(*p)) {
            out[0] = '\0';
            return 0;
        }
        if (chars % 64 == 0) put('\n');
        put(*p);
        ++chars;
    }
    put('\n');
    for (const char* s = END; *s; ++s) put(*s);
    put('\n');
    if (chars < MIN_BASE64 || n >= outSize) {
        out[0] = '\0';
        return 0;
    }
    out[n] = '\0';
    return n;
}

}  // namespace pem
