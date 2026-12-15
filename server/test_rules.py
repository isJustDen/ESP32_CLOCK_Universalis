"""Тесты правил голосовых команд. Запуск: python -m pytest test_rules.py"""

from datetime import datetime

from rules import understand

STATE = {
    "air": {"level": "Хорошо", "advice": "Проветривать не нужно", "co2": 650.0,
            "pm25": 4.2, "temperature": 23.4},
    "radiation": {"dynamic": 11.0, "alarm": False},
    "weather": {"city": "Petropavlovsk", "temp": -12.4, "description": "снег"},
    "sound": {"volume": 10},
}


def test_radio_on_off_next():
    assert understand("Включи радио", STATE).action == "radio_on"
    assert understand("выключи музыку!", STATE).action == "radio_off"
    a = understand("включи радио номер 3", STATE)
    assert (a.action, a.value) == ("radio_on", 3)
    a = understand("включи третью станцию", STATE)
    assert (a.action, a.value) == ("radio_on", 3)
    assert understand("переключи радио", STATE).action == "radio_next"


def test_volume():
    a = understand("громкость 15", STATE)
    assert (a.action, a.value) == ("volume", 15)
    a = understand("громкость десять", STATE)
    assert a.value == 10
    assert understand("сделай громче", STATE).value == 13
    assert understand("тише", STATE).value == 7
    assert understand("громкость 50", STATE).value == 21


def test_time_and_date():
    now = datetime(2026, 12, 13, 9, 5)
    assert understand("который час", STATE, now).reply == "Сейчас 9 часов 05 минут."
    assert "13 декабря" in understand("какое сегодня число", STATE, now).reply


def test_sensors():
    assert "650" in understand("какой воздух в комнате?", STATE).reply
    assert "11" in understand("какой радиационный фон", STATE).reply
    assert "минус 12" in understand("какая погода", STATE).reply


def test_free_question_goes_to_llm():
    assert understand("расскажи анекдот про программистов", STATE) is None


def test_no_state():
    assert "не могу" in understand("какой воздух", None).reply.lower()


# --- Английские правила (rules_en.py) ---
from rules_en import understand as understand_en  # noqa: E402


def test_en_radio_and_volume():
    assert understand_en("Turn on the radio", STATE).action == "radio_on"
    assert understand_en("stop the music", STATE).action == "radio_off"
    a = understand_en("play station number 3", STATE)
    assert (a.action, a.value) == ("radio_on", 3)
    assert understand_en("next station", STATE).action == "radio_next"
    a = understand_en("volume fifteen", STATE)
    assert (a.action, a.value) == ("volume", 15)
    assert understand_en("louder please", STATE).value == 13


def test_en_time_and_sensors():
    now = datetime(2026, 12, 13, 9, 5)
    assert understand_en("what time is it", STATE, now).reply == "It is 9:05."
    assert "December 13" in understand_en("what is the date today", STATE, now).reply
    assert "650" in understand_en("how is the air?", STATE).reply
    assert "11" in understand_en("radiation level", STATE).reply
    assert "-12" in understand_en("what's the weather", STATE).reply


def test_en_free_question():
    assert understand_en("tell me a joke about programmers", STATE) is None
