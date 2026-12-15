"""
rules_en — те же голосовые команды, что в rules.py, но на английском.

Что делает:
    «turn on the radio», «louder», «what time is it», «how is the air» —
    выбирает ответ и команду для часов. Не команда — None, тогда отвечает
    языковая модель (если включена).

Почему так:
    - Отдельный файл, а не смесь языков в rules.py: правила проще читать
      и править, и русские основы слов не ловят английские фразы.
    - Команды часам (action) те же самые: radio_on, volume и т. д.,
      поэтому прошивке всё равно, на каком языке был вопрос.

С чем связан:
    voice_server.py (выбирает rules или rules_en по заголовку X-Lang),
    rules.py (Answer, normalize, has), test_rules.py (тесты).

Как проверить:
    python -m pytest test_rules.py
"""

from __future__ import annotations

import re
from datetime import datetime

from rules import Answer, has, normalize

NUMBER_WORDS = {
    "zero": 0, "one": 1, "first": 1, "two": 2, "second": 2, "three": 3, "third": 3,
    "four": 4, "fourth": 4, "five": 5, "fifth": 5, "six": 6, "sixth": 6,
    "seven": 7, "seventh": 7, "eight": 8, "eighth": 8, "nine": 9, "ten": 10,
    "eleven": 11, "twelve": 12, "thirteen": 13, "fourteen": 14, "fifteen": 15,
    "sixteen": 16, "seventeen": 17, "eighteen": 18, "nineteen": 19, "twenty": 20,
    "max": 21, "maximum": 21,
}

MONTHS = ["January", "February", "March", "April", "May", "June", "July",
          "August", "September", "October", "November", "December"]
DAYS = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]


def find_number(text: str) -> int | None:
    """Первое число во фразе: цифрами или словом."""
    m = re.search(r"\d+", text)
    if m:
        return int(m.group())
    for word in text.split():
        if word in NUMBER_WORDS:
            return NUMBER_WORDS[word]
    return None


def _num(value, digits: int = 0) -> str | None:
    return None if value is None else f"{value:.{digits}f}"


def air_reply(state: dict | None) -> str:
    air = (state or {}).get("air") or {}
    if not air:
        return "I can't get readings from the clock."
    parts = [f"Air quality: {str(air.get('level', 'no data')).lower()}."]
    if _num(air.get("co2")):
        parts.append(f"CO2 is {_num(air.get('co2'))} ppm.")
    if _num(air.get("pm25")):
        parts.append(f"Dust is {_num(air.get('pm25'))} micrograms.")
    if _num(air.get("temperature"), 1):
        parts.append(f"Temperature is {_num(air.get('temperature'), 1)} degrees.")
    return " ".join(parts)


def radiation_reply(state: dict | None) -> str:
    rad = (state or {}).get("radiation") or {}
    now = _num(rad.get("dynamic"))
    if now is None:
        return "The radiation counter has no reading yet."
    text = f"Radiation is {now} microroentgen per hour."
    text += " That is above normal, alarm!" if rad.get("alarm") else " That is normal."
    return text


def weather_reply(state: dict | None) -> str:
    w = (state or {}).get("weather") or {}
    if not w:
        return "No weather yet: the clock hasn't fetched it."
    temp = w.get("temp")
    temp_text = f"{temp:.0f} degrees" if temp is not None else "no data"
    return f"In {w.get('city', '')} it is {temp_text}, {w.get('description', '')}."


def understand(text: str, state: dict | None, now: datetime | None = None) -> Answer | None:
    """Ответ по правилам или None, если это не команда."""
    t = normalize(text)
    now = now or datetime.now()
    if not t:
        return Answer("I didn't catch that.")

    # --- Радио ---
    if has(t, "radio", "music", "station"):
        if has(t, "off", "stop", "enough"):
            return Answer("Turning the radio off.", "radio_off")
        if has(t, "next", "switch", "change", "another"):
            return Answer("Switching.", "radio_next", 1)
        if has(t, "previous", "back"):
            return Answer("Previous station.", "radio_next", -1)
        number = find_number(t)
        if number:
            return Answer(f"Playing station number {number}.", "radio_on", number)
        return Answer("Turning the radio on.", "radio_on", 0)
    if t in ("stop", "quiet", "silence", "shut up", "enough"):
        return Answer("Okay.", "radio_off")

    # --- Громкость ---
    if has(t, "volume"):
        number = find_number(t)
        if number is not None:
            number = max(0, min(21, number))
            return Answer(f"Volume {number}.", "volume", number)
    if has(t, "louder") or (has(t, "turn") and has(t, "up")):
        current = ((state or {}).get("sound") or {}).get("volume", 10)
        return Answer("Louder.", "volume", min(21, current + 3))
    if has(t, "quieter", "softer") or (has(t, "turn") and has(t, "down")):
        current = ((state or {}).get("sound") or {}).get("volume", 10)
        return Answer("Quieter.", "volume", max(0, current - 3))

    # --- Время и дата ---
    if has(t, "time") and has(t, "what", "tell"):
        return Answer(f"It is {now.hour}:{now.minute:02d}.")
    if has(t, "date") or (has(t, "day") and has(t, "what", "today")):
        return Answer(f"Today is {DAYS[now.weekday()]}, {MONTHS[now.month - 1]} {now.day}.")

    # --- Показания часов ---
    if has(t, "air", "co2", "carbon", "stuffy", "ventilat", "dust", "humid", "temperature"):
        return Answer(air_reply(state))
    if has(t, "radiation", "background", "geiger", "roentgen"):
        return Answer(radiation_reply(state))
    if has(t, "weather", "outside", "forecast"):
        return Answer(weather_reply(state))
    if has(t, "refresh", "update"):
        return Answer("Refreshing data from the internet.", "refresh")

    return None
