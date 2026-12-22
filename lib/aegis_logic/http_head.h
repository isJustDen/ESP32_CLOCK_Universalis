// =============================================================================
//  http_head — разбор начала HTTP-запроса в памяти фиксированного размера
// =============================================================================
//  Что делает:
//    Получает запрос по одному байту и достаёт из него путь («/stream») и
//    заголовок Authorization. Остальные заголовки пропускает.
//
//  Почему так:
//    Сервер камеры раньше читал строки в String без ограничения длины: строка
//    без конца за 3 с выросла бы до мегабайт в общей с экраном и звуком
//    памяти (пачка 22.12, A7). Здесь памяти ровно два буфера.
//    Длинный посторонний заголовок (User-Agent встроенных браузеров бывает
//    длиннее 256 символов) — не ошибка: лишнее просто пропускаем. Отказ 431 —
//    только если не влезла нужная строка или весь запрос больше MAX_TOTAL.
//
//  С чем связан:
//    services/cam_stream.
//
//  Как проверить:
//    pio test -e native -f test_http_head
// =============================================================================
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace http_head {

class Parser {
public:
    enum class State : uint8_t {
        Reading,   // нужны ещё байты
        Done,      // заголовки кончились
        Bad,       // не GET или мусор
        TooLarge,  // не влезло: ответ 431
    };

    static constexpr size_t LINE_SIZE = 256;
    static constexpr size_t PATH_SIZE = 64;
    static constexpr size_t MAX_TOTAL = 8192;

    State feed(char c);
    State state() const { return state_; }

    const char* path() const { return path_; }  // без «?…»
    const char* auth() const { return auth_; }  // значение Authorization или ""

private:
    State endOfLine();

    char line_[LINE_SIZE] = "";
    char auth_[LINE_SIZE] = "";
    char path_[PATH_SIZE] = "";
    size_t len_ = 0;
    size_t total_ = 0;
    bool overflow_ = false;
    bool first_ = true;
    State state_ = State::Reading;
};

}  // namespace http_head
