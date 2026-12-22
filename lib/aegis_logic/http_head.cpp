// http_head.cpp — описание модуля в http_head.h

#include "http_head.h"

#include <string.h>

namespace http_head {

static constexpr char AUTH[] = "authorization:";
static constexpr size_t AUTH_LEN = sizeof(AUTH) - 1;

// Имена заголовков не зависят от регистра.
static bool isAuth(const char* line) {
    for (size_t i = 0; i < AUTH_LEN; ++i) {
        char c = line[i];
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
        if (c != AUTH[i]) return false;
    }
    return true;
}

Parser::State Parser::feed(char c) {
    if (state_ != State::Reading) return state_;
    if (++total_ > MAX_TOTAL) return state_ = State::TooLarge;
    if (c == '\n') return state_ = endOfLine();
    if (len_ + 1 < LINE_SIZE) {
        line_[len_++] = c;
    } else {
        overflow_ = true;
    }
    return state_;
}

Parser::State Parser::endOfLine() {
    while (len_ > 0 && (line_[len_ - 1] == '\r' || line_[len_ - 1] == ' ')) --len_;
    line_[len_] = '\0';
    const bool overflow = overflow_;
    const size_t len = len_;
    len_ = 0;
    overflow_ = false;

    if (first_) {  // «GET /stream?x=1 HTTP/1.1»
        first_ = false;
        if (strncmp(line_, "GET /", 5) != 0) return State::Bad;
        if (overflow) return State::TooLarge;
        const char* start = line_ + 4;
        if (strchr(start, ' ') == nullptr) return State::Bad;
        const size_t n = strcspn(start, " ?");
        if (n >= PATH_SIZE) return State::TooLarge;
        memcpy(path_, start, n);
        path_[n] = '\0';
        return State::Reading;
    }
    if (len == 0 && !overflow) return State::Done;  // пустая строка — конец заголовков
    if (isAuth(line_)) {
        if (overflow) return State::TooLarge;
        const char* v = line_ + AUTH_LEN;
        while (*v == ' ') ++v;
        memcpy(auth_, v, strlen(v) + 1);
    }
    return State::Reading;
}

}  // namespace http_head
