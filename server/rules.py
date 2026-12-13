"""
rules — понять команду из распознанной фразы, без языковой модели.

Что делает:
    По словам во фразе («включи радио», «громче», «какой воздух») выбирает
    ответ и команду для часов. Если фраза не похожа ни на одну команду,
    возвращает None — тогда отвечает языковая модель (если включена).

Почему так:
    - Команды часам должны работать всегда: без интернета, без ключа
      Claude, мгновенно и бесплатно (ТЗ: «команды по правилам, свободные
      вопросы по желанию через языковую модель»).
    - Распознавание речи пишет числа то цифрами, то словами («громкость
      десять»), поэтому понимаем оба варианта.

С чем связан:
    voice_server.py (вызывает understand), test_rules.py (тесты).

Как проверить:
    python -m pytest test_rules.py
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from datetime import datetime

NUMBER_WORDS = {
    "ноль": 0, "один": 1, "одну": 1, "первую": 1, "первая": 1, "два": 2, "две": 2,
    "вторую": 2, "три": 3, "третью": 3, "четыре": 4, "четвёртую": 4, "четвертую": 4,
    "пять": 5, "пятую": 5, "шесть": 6, "шестую": 6, "семь": 7, "седьмую": 7,
    "восемь": 8, "восьмую": 8, "девять": 9, "десять": 10, "одиннадцать": 11,
    "двенадцать": 12, "тринадцать": 13, "четырнадцать": 14, "пятнадцать": 15,
    "шестнадцать": 16, "семнадцать": 17, "восемнадцать": 18, "девятнадцать": 19,
    "двадцать": 20, "максимум": 21, "максимальную": 21,
}

MONTHS = ["января", "февраля", "марта", "апреля", "мая", "июня", "июля",
          "августа", "сентября", "октября", "ноября", "декабря"]
DAYS = ["понедельник", "вторник", "среда", "четверг", "пятница", "суббота", "воскресенье"]


@dataclass
class Answer:
    reply: str           # что сказать вслух
    action: str = ""     # команда часам: radio_on, radio_off, radio_next, volume, refresh
    value: int = 0


def normalize(text: str) -> str:
    """Нижний регистр, ё -> е, без знаков препинания."""
    text = text.lower().replace("ё", "е")
    text = re.sub(r"[^\w\s]", " ", text)
    return re.sub(r"\s+", " ", text).strip()


def find_number(text: str) -> int | None:
    """Первое число во фразе: цифрами или словом."""
    m = re.search(r"\d+", text)
    if m:
        return int(m.group())
    for word in text.split():
        if word in NUMBER_WORDS:
            return NUMBER_WORDS[word]
    return None


def has(text: str, *stems: str) -> bool:
    """Есть ли во фразе слово, начинающееся с одной из основ."""
    words = text.split()
    return any(w.startswith(s) for w in words for s in stems)


def _fmt(value, digits: int = 0) -> str | None:
    if value is None:
        return None
    return f"{value:.{digits}f}".replace(".", ",")


def air_reply(state: dict | None) -> str:
    air = (state or {}).get("air") or {}
    if not air:
        return "Не могу получить показания с часов."
    parts = [f"Воздух: {air.get('level', 'нет данных').lower()}."]
    co2 = _fmt(air.get("co2"))
    if co2:
        parts.append(f"Углекислый газ {co2} ppm.")
    pm = _fmt(air.get("pm25"))
    if pm:
        parts.append(f"Пыль {pm} микрограмм.")
    t = _fmt(air.get("temperature"), 1)
    if t:
        parts.append(f"Температура {t} градуса.")
    advice = air.get("advice")
    if advice:
        parts.append(advice)
    return " ".join(parts)


def radiation_reply(state: dict | None) -> str:
    rad = (state or {}).get("radiation") or {}
    now = _fmt(rad.get("dynamic"))
    if now is None:
        return "Счётчик радиации пока не дал показаний."
    text = f"Радиация {now} микрорентген в час."
    text += " Это выше нормы, тревога!" if rad.get("alarm") else " Это норма."
    return text


def weather_reply(state: dict | None) -> str:
    w = (state or {}).get("weather") or {}
    if not w:
        return "Погоды пока нет: часы ещё не получили её из интернета."
    temp = w.get("temp")
    temp_text = f"{temp:+.0f}".replace("+", "плюс ").replace("-", "минус ") if temp is not None else "нет данных"
    return f"В городе {w.get('city', '')} {temp_text} градусов, {w.get('description', '')}."


def understand(text: str, state: dict | None, now: datetime | None = None) -> Answer | None:
    """Ответ по правилам или None, если это не команда."""
    t = normalize(text)
    now = now or datetime.now()
    if not t:
        return Answer("Я ничего не расслышал.")

    # --- Радио ---
    if has(t, "радио", "музык", "станци"):
        if has(t, "выключ", "останов", "стоп", "хватит", "убер"):
            return Answer("Выключаю радио.", "radio_off")
        if has(t, "следующ", "переключ", "другую", "смени"):
            return Answer("Переключаю.", "radio_next", 1)
        if has(t, "предыдущ"):
            return Answer("Предыдущая станция.", "radio_next", -1)
        number = find_number(t)
        if number:
            return Answer(f"Включаю станцию номер {number}.", "radio_on", number)
        return Answer("Включаю радио.", "radio_on", 0)
    if t in ("стоп", "тихо", "замолчи", "хватит"):
        return Answer("Хорошо.", "radio_off")

    # --- Громкость ---
    if has(t, "громкост"):
        number = find_number(t)
        if number is not None:
            number = max(0, min(21, number))
            return Answer(f"Громкость {number}.", "volume", number)
    if has(t, "громче"):
        current = ((state or {}).get("sound") or {}).get("volume", 10)
        return Answer("Громче.", "volume", min(21, current + 3))
    if has(t, "тише"):
        current = ((state or {}).get("sound") or {}).get("volume", 10)
        return Answer("Тише.", "volume", max(0, current - 3))

    # --- Время и дата ---
    if has(t, "котор") and has(t, "час") or has(t, "время", "времени"):
        return Answer(f"Сейчас {now.hour} часов {now.minute:02d} минут.")
    if has(t, "число", "дата", "дату") or (has(t, "день") and has(t, "какой", "сегодня")):
        return Answer(f"Сегодня {DAYS[now.weekday()]}, {now.day} {MONTHS[now.month - 1]}.")

    # --- Показания часов ---
    if has(t, "воздух", "углекисл", "co2", "со2", "душно", "проветр", "пыл", "влажн", "температур"):
        return Answer(air_reply(state))
    if has(t, "радиац", "фон", "рентген"):
        return Answer(radiation_reply(state))
    if has(t, "погод", "на улице", "улиц"):
        return Answer(weather_reply(state))
    if has(t, "обнови"):
        return Answer("Обновляю данные из интернета.", "refresh")

    return None
