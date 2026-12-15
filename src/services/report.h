// =============================================================================
//  report — тексты сводок для Telegram (и позже для голосового ассистента)
// =============================================================================
//  Что делает:
//    Собирает из core/state готовый текст: полная сводка, только воздух,
//    только радиация, погода, рынки.
//
//  Почему так:
//    Тексты в одном месте: Telegram-бот, ежедневная сводка и (этап 5)
//    голосовой ответ «какой сейчас воздух?» говорят одинаково.
//    Нет данных — пишем «нет данных», а не 0 или nan.
//
//  С чем связан:
//    core/state, services/telegram_task.
//
//  Как проверить:
//    В Telegram: /status, /air, /rad, /weather, /markets, /stats.
// =============================================================================
#pragma once

#include <stddef.h>

#include "core/state.h"

namespace report {

void full(const state::Snapshot& s, char* out, size_t size);
void air(const state::Snapshot& s, char* out, size_t size);
void radiation(const state::Snapshot& s, char* out, size_t size);
void weather(const state::Snapshot& s, char* out, size_t size);
void markets(const state::Snapshot& s, char* out, size_t size);
// За последние hours часов: минимум / среднее / максимум по истории (/stats).
void stats(uint32_t hours, char* out, size_t size);
// Неделя против прошлой (из архива по дням): средние CO₂, пыли, температуры,
// влажности. Нет данных за обе недели — пусто. Команда /week и сводка по понедельникам.
void weekly(char* out, size_t size);
// Напоминания на сегодня (для утренней сводки). Пусто — ничего не пишет.
void remindersToday(char* out, size_t size);

}  // namespace report
