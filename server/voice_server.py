"""
voice_server — сервер голоса для часов AegisDesk.

Что делает:
    Часы присылают запись фразы (WAV, 16 кГц) на POST /api/voice.
    Сервер:
      1. распознаёт русскую речь (faster-whisper, работает на этом компьютере);
      2. понимает команду по правилам (rules.py): радио, громкость, время,
         воздух, радиация, погода. Показания берёт с самих часов
         (http://<адрес часов>/api/state);
      3. на свободный вопрос отвечает через Claude (если задан ключ
         и AEGIS_LLM=1), коротко, чтобы удобно слушать;
      4. озвучивает ответ (Piper, русский голос, тоже на этом компьютере)
         и отдаёт часам JSON со ссылкой на WAV.

Почему так:
    - Распознавание и синтез — локально: голос из комнаты не уходит
      в интернет. В интернет (Claude) уходит только текст свободного
      вопроса и только если ты это включил.
    - Ключ AEGIS_KEY обязателен: сервер слушает домашнюю сеть, и без ключа
      любое устройство в ней тратило бы твой ключ Claude. Без AEGIS_KEY
      сервер не запускается. Ключ сравнивается hmac.compare_digest — время
      ответа не подсказывает, сколько первых символов совпало.
    - Один файл и простые библиотеки: проще читать и запускать.

С чем связан:
    rules.py, прошивка: src/services/voice.cpp (клиент), src/services/audio.cpp.

Как проверить:
    См. server/README.md: запуск, проверка curl-ом, настройка часов.
"""

from __future__ import annotations

import hmac
import io
import json
import logging
import os
import time
import urllib.request
import uuid
import wave
from pathlib import Path

import numpy as np
from fastapi import FastAPI, Header, HTTPException, Request
from fastapi.responses import FileResponse

from rules import Answer, understand
from rules_en import understand as understand_en

# --- Настройки из переменных окружения (или файла .env, см. README) ----------------
HERE = Path(__file__).parent


def load_env_file() -> None:
    """Прочитать server/.env, если он есть (простой формат ИМЯ=значение)."""
    env = HERE / ".env"
    if not env.exists():
        return
    for line in env.read_text(encoding="utf-8").splitlines():
        line = line.strip()
        if line and not line.startswith("#") and "=" in line:
            name, value = line.split("=", 1)
            os.environ.setdefault(name.strip(), value.strip())


load_env_file()

AEGIS_KEY = os.environ.get("AEGIS_KEY", "")
if len(AEGIS_KEY) < 8:
    raise SystemExit(
        "Задай AEGIS_KEY (не короче 8 символов, латиница и цифры) в server/.env — "
        "без ключа сервер не запускается. Тот же ключ: set vkey ... на часах."
    )
WHISPER_MODEL = os.environ.get("AEGIS_WHISPER_MODEL", "small")
PIPER_VOICE = os.environ.get("AEGIS_PIPER_VOICE", str(HERE / "voices" / "ru_RU-irina-medium.onnx"))
# Английский голос (часы с lang en). Нет файла — отвечаем русским голосом.
PIPER_VOICE_EN = os.environ.get("AEGIS_PIPER_VOICE_EN", str(HERE / "voices" / "en_US-lessac-medium.onnx"))
LLM_ENABLED = os.environ.get("AEGIS_LLM", "0") == "1"
LLM_MODEL = os.environ.get("AEGIS_LLM_MODEL", "claude-opus-5-5")

# Самая длинная запись с часов — до 9 с (около 290 КБ). 2 МБ — с большим запасом,
# но не даёт одному запросу съесть память компьютера.
MAX_AUDIO_BYTES = 2 * 1024 * 1024

TTS_DIR = HERE / "tts"
TTS_KEEP = 20  # сколько последних ответов хранить

log = logging.getLogger("aegis")
logging.basicConfig(level=logging.INFO, format="%(asctime)s %(message)s", datefmt="%H:%M:%S")

# --- Распознавание речи -----------------------------------------------------------------
from faster_whisper import WhisperModel  # noqa: E402

log.info("Загружаю распознавание речи (модель %s)...", WHISPER_MODEL)
# int8 на процессоре: модель small распознаёт фразу за 1-3 с без видеокарты.
whisper = WhisperModel(WHISPER_MODEL, device="cpu", compute_type="int8")


def wav_to_float(wav_bytes: bytes) -> np.ndarray:
    """WAV (16 бит) -> отсчёты float32 16 кГц, моно, как ждёт Whisper.

    Разбираем сами, а не через библиотеку av внутри faster-whisper:
    её новые версии несовместимы с faster-whisper 1.2.1, а формат от часов
    известен и простой.
    """
    with wave.open(io.BytesIO(wav_bytes), "rb") as w:
        if w.getsampwidth() != 2:
            raise ValueError("нужен 16-битный WAV")
        rate, channels = w.getframerate(), w.getnchannels()
        pcm = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2")
    audio = pcm.reshape(-1, channels).mean(axis=1) / 32768.0
    if rate != 16000:  # часы шлют 16 кГц; другое — пересчитать
        n = int(len(audio) * 16000 / rate)
        audio = np.interp(np.linspace(0, len(audio) - 1, n), np.arange(len(audio)), audio)
    return audio.astype(np.float32)


def transcribe(wav_bytes: bytes, lang: str = "ru") -> str:
    segments, _ = whisper.transcribe(
        wav_to_float(wav_bytes),
        language=lang,
        beam_size=1,
        vad_filter=True,  # отрезать тишину по краям
    )
    return " ".join(s.text.strip() for s in segments).strip()


# --- Синтез речи ---------------------------------------------------------------------------
from piper_tts import PiperVoice  # noqa: E402

log.info("Загружаю голос %s...", PIPER_VOICE)
voice = PiperVoice.load(PIPER_VOICE)
voice_en = None
if Path(PIPER_VOICE_EN).exists():
    log.info("Загружаю английский голос %s...", PIPER_VOICE_EN)
    voice_en = PiperVoice.load(PIPER_VOICE_EN)
else:
    log.info("Английского голоса нет (%s): по-английски ответит русский голос", PIPER_VOICE_EN)


def synthesize(text: str, lang: str = "ru") -> str:
    """Озвучить текст, вернуть имя файла в TTS_DIR."""
    TTS_DIR.mkdir(exist_ok=True)
    name = f"{int(time.time())}-{uuid.uuid4().hex[:6]}.wav"
    speaker = voice_en if lang == "en" and voice_en is not None else voice
    with wave.open(str(TTS_DIR / name), "wb") as wav_file:
        speaker.synthesize_wav(text, wav_file)
    # Старые ответы удаляем, чтобы папка не росла.
    files = sorted(TTS_DIR.glob("*.wav"))
    for old in files[:-TTS_KEEP]:
        old.unlink(missing_ok=True)
    return name


# --- Свободные вопросы: Claude ---------------------------------------------------------------
SYSTEM_PROMPT = (
    "Ты голосовой помощник настольных часов AegisDesk. Ответ прозвучит вслух "
    "через маленький динамик, поэтому отвечай по-русски, одним-двумя короткими "
    "предложениями, без списков, разметки, ссылок и эмодзи. Числа пиши так, "
    "как их удобно произносить. Если в вопросе нужны показания комнаты "
    "(воздух, температура, радиация, погода), бери их из данных часов, "
    "которые приложены к вопросу. Если не знаешь ответа — так и скажи."
)
SYSTEM_PROMPT_EN = (
    "You are the voice assistant of the AegisDesk desk clock. The answer will be "
    "spoken through a small speaker, so reply in English in one or two short "
    "sentences, without lists, markup, links or emoji. Write numbers the way "
    "they are easy to say. If the question needs room readings (air, "
    "temperature, radiation, weather), take them from the clock data attached "
    "to the question. If you don't know the answer, say so."
)

llm = None
if LLM_ENABLED:
    import anthropic

    # Ключ берётся из ANTHROPIC_API_KEY или из входа `ant auth login`.
    try:
        llm = anthropic.Anthropic(timeout=25.0)
        log.info("Свободные вопросы: Claude (%s)", LLM_MODEL)
    except anthropic.AnthropicError as e:
        # Нет ключа — сервер всё равно работает, только без свободных вопросов.
        log.warning("Claude не настроен (%s). Выполни `ant auth login` или задай ANTHROPIC_API_KEY", e)
else:
    log.info("Свободные вопросы выключены (AEGIS_LLM=1, чтобы включить)")


def ask_llm(question: str, state: dict | None, lang: str = "ru") -> str:
    en = lang == "en"
    if llm is None:
        return ("I only understand commands: radio, volume, time, air, radiation and weather." if en else
                "Я понимаю только команды: радио, громкость, время, воздух, радиация и погода.")
    import anthropic

    context = json.dumps(state or {}, ensure_ascii=False)
    try:
        response = llm.beta.messages.create(
            model=LLM_MODEL,
            max_tokens=1024,
            # Короткий голосовой ответ: низкие «усилия» = быстрее и дешевле.
            output_config={"effort": "low"},
            # Если модель откажется отвечать, запрос сам повторится на другой модели.
            betas=["server-side-fallback-2026-07-01"],
            fallbacks="default",
            system=SYSTEM_PROMPT_EN if en else SYSTEM_PROMPT,
            messages=[{
                "role": "user",
                "content": (f"Clock data: {context}\n\nQuestion: {question}" if en else
                            f"Данные часов: {context}\n\nВопрос: {question}"),
            }],
        )
    except anthropic.AuthenticationError:
        log.warning("Claude: нет ключа или он неверный")
        return "The language model key is not set." if en else "Не настроен ключ языковой модели."
    except anthropic.RateLimitError:
        return "The language model is busy, ask a bit later." if en else "Языковая модель сейчас перегружена, спроси чуть позже."
    except anthropic.APIStatusError as e:
        log.warning("Claude: ошибка %s", e.status_code)
        return "The language model returned an error." if en else "Языковая модель ответила ошибкой."
    except anthropic.APIConnectionError:
        return "No connection to the language model." if en else "Нет связи с языковой моделью."

    if response.stop_reason == "refusal":
        return "I won't answer that one." if en else "На этот вопрос я не отвечу."
    text = " ".join(b.text for b in response.content if b.type == "text").strip()
    return text or ("I don't know what to say." if en else "Не знаю, что ответить.")


# --- Показания часов -----------------------------------------------------------------------
def fetch_state(device_ip: str) -> dict | None:
    """Забрать /api/state с часов, которые прислали вопрос."""
    try:
        # /api/state закрыт паролем; сервер голоса входит своим ключом (тот же vkey).
        req = urllib.request.Request(f"http://{device_ip}/api/state", headers={"X-Key": AEGIS_KEY})
        with urllib.request.urlopen(req, timeout=2) as r:
            return json.loads(r.read().decode("utf-8"))
    except Exception as e:  # часы могли не ответить — отвечаем без показаний
        log.warning("Не удалось получить показания с %s: %s", device_ip, e)
        return None


# --- HTTP ----------------------------------------------------------------------------------------
app = FastAPI(title="AegisDesk voice")


@app.post("/api/voice")
async def api_voice(request: Request, x_key: str = Header(default=""), x_lang: str = Header(default="ru")):
    if not hmac.compare_digest(x_key.encode("utf-8"), AEGIS_KEY.encode("utf-8")):
        raise HTTPException(status_code=401, detail="bad key")
    # Не больше MAX_AUDIO_BYTES: читаем кусками и обрываем, чтобы огромный
    # запрос не занял всю память компьютера.
    declared = request.headers.get("content-length", "")
    if declared.isdigit() and int(declared) > MAX_AUDIO_BYTES:
        raise HTTPException(status_code=413, detail="audio too long")
    chunks: list[bytes] = []
    size = 0
    async for chunk in request.stream():
        size += len(chunk)
        if size > MAX_AUDIO_BYTES:
            raise HTTPException(status_code=413, detail="audio too long")
        chunks.append(chunk)
    wav_bytes = b"".join(chunks)
    if len(wav_bytes) < 1000:
        raise HTTPException(status_code=400, detail="empty audio")

    # Язык берём из заголовка X-Lang (часы шлют язык своего экрана).
    lang = "en" if x_lang.strip().lower().startswith("en") else "ru"
    t0 = time.time()
    try:
        heard = transcribe(wav_bytes, lang)
    except (wave.Error, ValueError, EOFError) as e:
        raise HTTPException(status_code=400, detail=f"bad wav: {e}")
    t1 = time.time()
    state = fetch_state(request.client.host) if request.client else None

    answer = (understand_en if lang == "en" else understand)(heard, state)
    if answer is None:
        answer = Answer(ask_llm(heard, state, lang))
    t2 = time.time()

    audio_name = synthesize(answer.reply, lang)
    t3 = time.time()
    log.info("«%s» -> «%s» %s | распознавание %.1f с, ответ %.1f с, голос %.1f с",
             heard, answer.reply, answer.action, t1 - t0, t2 - t1, t3 - t2)

    return {
        "heard": heard,
        "reply": answer.reply,
        "audio": f"/tts/{audio_name}",
        "action": answer.action,
        "value": answer.value,
    }


@app.get("/tts/{name}")
def tts_file(name: str):
    # Только имена файлов из папки tts, без путей вида ../
    path = TTS_DIR / Path(name).name
    if not path.exists():
        raise HTTPException(status_code=404)
    return FileResponse(path, media_type="audio/wav")


@app.get("/")
def health():
    return {"ok": True, "llm": LLM_ENABLED, "whisper": WHISPER_MODEL, "english_voice": voice_en is not None}


if __name__ == "__main__":
    import uvicorn

    port = int(os.environ.get("AEGIS_PORT", "8765"))
    # Сервер вне домашней сети: без https запись голоса и ключ идут открытым
    # текстом. Файлы сертификата и ключа — в .env (см. README, раздел «HTTPS»).
    cert = os.environ.get("AEGIS_TLS_CERT") or None
    cert_key = os.environ.get("AEGIS_TLS_KEY") or None
    # 0.0.0.0 — слушать домашнюю сеть, иначе часы не достучатся.
    uvicorn.run(app, host="0.0.0.0", port=port, ssl_certfile=cert, ssl_keyfile=cert_key)
