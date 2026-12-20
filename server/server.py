import asyncio
import io
import json
import logging
import ssl
import wave
import pathlib
import sys

import aiohttp
import websockets
from websockets.asyncio.server import ServerConnection

from vkpymusic import Service

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
)
logger = logging.getLogger("server")
path = pathlib.Path(sys.argv[0]).parent.resolve()
FFMPEG = r"D:\Florest\Programming\Charlie Voice Assistant\server\ffmpeg-2026-12-17-git-56e11dfd4e-full_build\bin\ffmpeg.exe"

# ==================== КОНФИГ ====================
GPT_URL = "https://gpt.florest.dev/api/chat/completions/create"
STT_URL = "https://gpt.florest.dev/api/stt"
TTS_URL = "https://gpt.florest.dev/api/tts"
WEATHER_API_URL = "https://api.open-meteo.com/v1/forecast"
GEO_API_URL = "https://geocoding-api.open-meteo.com/v1/search"

STT_VERIFY_SSL = True
GPT_VERIFY_SSL = True

MIC_RATE = 16000
MIC_CHANNELS = 1
MIC_SAMPWIDTH = 2
PCM_BYTES_PER_SEC = MIC_RATE * MIC_SAMPWIDTH  # 32000

# Размер чанка для стрима музыки: ~128 мс PCM.
# Больше чанк — меньше overhead на WebSocket-фреймы, но больше задержка.
STREAM_CHUNK = 4096

# Преффетч: сколько байт набрать до старта отправки (≈300 мс).
PREBUFFER_BYTES = int(PCM_BYTES_PER_SEC * 0.30)

# Jitter buffer: максимально допустимое отставание/опережение.
# Если продюсер убежал вперёд — ждём; если отстал — не ждём (ffmpeg сам пейсит).
MAX_BUFFER_BYTES = PCM_BYTES_PER_SEC * 2  # 2 секунды

USER_AGENT = "VKAndroidApp/4.13.1-1206 (Android 4.4.3; SDK 19; armeabi; ; ru)"

# ==================== ГЛОБАЛЬНЫЕ РЕСУРСЫ ====================
_http_session: aiohttp.ClientSession | None = None
_vk_service: Service | None = None
_vk_service_lock = asyncio.Lock()


async def get_http_session() -> aiohttp.ClientSession:
    global _http_session
    if _http_session is None or _http_session.closed:
        connector = aiohttp.TCPConnector(ssl=None, limit=32)
        _http_session = aiohttp.ClientSession(
            connector=connector,
            headers={"User-Agent": USER_AGENT},
            timeout=aiohttp.ClientTimeout(total=120),
        )
    return _http_session


async def get_vk_service() -> Service:
    """Ленивая инициализация VK-сервиса (блокирующая операция — в потоке)."""
    global _vk_service
    if _vk_service is not None:
        return _vk_service
    async with _vk_service_lock:
        if _vk_service is None:
            _vk_service = await asyncio.to_thread(Service.parse_config)
    return _vk_service


# ==================== ЭМОЦИИ ====================
EMOTION_KEYWORDS = {
    "music":   ("музык", "песн", "включаю", "композиц", "трек", "play", "song"),
    "heart":   ("любл", "обожа", "сердц", "love", "heart"),
    "like":    ("нравится", "отличн", "класс", "супер", "здорово", "like", "great", "awesome"),
    "dislike": ("не нрав", "плохо", "ужасн", "отврат", "dislike", "bad", "terrible"),
    "joy":     ("рад", "смешн", "весел", "ура", "праздн", "счастл", "joy", "happy", "fun"),
    "sad":     ("груст", "жаль", "печаль", "плач", "sad", "sorry"),
    "angry":   ("злит", "бесит", "ненавиж", "ярост", "angry", "hate"),
    "think":   ("думаю", "возможно", "наверное", "хм", "think", "maybe"),
}


def detect_emotion(text: str, default: str = "neutral") -> str:
    if not text:
        return default
    tl = text.lower()
    for emo, keys in EMOTION_KEYWORDS.items():
        for k in keys:
            if k in tl:
                return emo
    return default


async def send_emotion(ws, emotion: str):
    if not emotion:
        return
    try:
        await ws.send(json.dumps({"type": "emotion", "emotion": emotion}))
    except Exception as e:
        logger.debug(f"send_emotion error: {e}")


# ==================== TTS ====================
def _tts_to_wav_bytes_sync(text: str, lang: str = "ru", timeout: float = 30.0) -> bytes:
    """Синхронный вызов TTS (выполняется в потоке)."""
    import requests

    if not text or not text.strip():
        raise ValueError("text is empty")

    resp = requests.post(
        TTS_URL,
        params={"text": text},
        headers={"User-Agent": USER_AGENT},
        timeout=timeout,
    )
    resp.raise_for_status()

    content_type = resp.headers.get("Content-Type", "")
    if not content_type.startswith("audio/"):
        raise RuntimeError(
            f"TTS API returned non-audio: {content_type!r}, "
            f"body[:200]={resp.content[:200]!r}"
        )
    body = resp.content
    if not body:
        raise RuntimeError("TTS API returned empty body")
    return body


async def tts_to_wav_bytes(text: str, lang: str = "ru") -> bytes:
    return await asyncio.to_thread(_tts_to_wav_bytes_sync, text, lang)


# ==================== GPT ====================
async def ask_gpt(prompt: str) -> str:
    session = await get_http_session()
    try:
        async with session.post(
            GPT_URL,
            json={
                "prompt": prompt
                + "\nТЫ - В УМНОЙ КОЛОНКЕ. ДАВАЙ КРАТКИЕ ОТВЕТЫ И БЕЗ ФОРМАТИРОВАНИЯ MARKDOWN. "
                  "НЕ ГОВОРИ МНОГО. НЕ ПИШИ НА ЛАТИНИЦЕ, АНГЛИЙСКИЕ СЛОВА - ТРАНСЛИТЕРАЦИЕЙ, "
                  "А ЦИФРЫ - СЛОВАМИ."
            },
            timeout=aiohttp.ClientTimeout(total=90),
        ) as resp:
            if resp.status != 200:
                body = await resp.text()
                logger.error(f"GPT HTTP {resp.status}: {body[:300]}")
                return "Не удалось получить ответ от ИИ."
            data = await resp.json()
            return data.get("answear") or data.get("response") or "Ошибка GPT"
    except Exception as e:
        logger.error(f"GPT ошибка: {e}")
        return "Не удалось получить ответ от ИИ."


# ==================== STT ====================
def _pcm_to_wav(pcm_bytes: bytes) -> bytes:
    buf = io.BytesIO()
    with wave.open(buf, "wb") as wf:
        wf.setnchannels(MIC_CHANNELS)
        wf.setsampwidth(MIC_SAMPWIDTH)
        wf.setframerate(MIC_RATE)
        wf.writeframes(pcm_bytes)
    return buf.getvalue()


async def recognize_speech(pcm_bytes: bytes) -> str:
    if not pcm_bytes:
        logger.warning("STT: пустой буфер")
        return ""

    wav_bytes = _pcm_to_wav(pcm_bytes)
    logger.info(f"STT: отправляю {len(wav_bytes)} байт WAV ({len(pcm_bytes)} PCM)")

    form = aiohttp.FormData()
    form.add_field("voice", wav_bytes, filename="voice.wav", content_type="audio/wav")

    session = await get_http_session()
    try:
        async with session.post(
            STT_URL, data=form, timeout=aiohttp.ClientTimeout(total=120),
        ) as resp:
            body = await resp.text()
            if resp.status != 200:
                logger.error(f"STT HTTP {resp.status}: {body[:500]}")
                return ""
            try:
                data = json.loads(body)
            except json.JSONDecodeError:
                logger.error(f"STT не JSON: {body[:300]}")
                return ""

        logger.info(f"STT raw response: {data}")
        parts = data.get("result") or []
        if isinstance(parts, list):
            return " ".join(str(p).strip() for p in parts if p).strip()
        return str(parts).strip()
    except asyncio.TimeoutError:
        logger.error("STT таймаут")
        return ""
    except Exception as e:
        logger.error(f"STT ошибка: {e}")
        return ""


# ==================== VK MUSIC ====================
def _vk_search_first_sync(query: str):
    """Синхронный поиск (в потоке)."""
    import asyncio as _asyncio  # noqa
    # service получаем снаружи; здесь — только поиск
    raise NotImplementedError


async def vk_search_first(query: str):
    service = await get_vk_service()
    try:
        songs = await asyncio.to_thread(service.search_songs_by_text, query, 5)
    except Exception as e:
        logger.error(f"[VK] search error: {e}")
        return None
    if not songs:
        return None
    return songs[0]


class MusicStream:
    """
    Управляет одним потоком музыки для конкретного WebSocket.

    Продюсер (ffmpeg) читает PCM и кладёт в очередь.
    Консюмер (sender task) отправляет чанки в WS с учётом backpressure.
    """

    def __init__(self, ws, song, chunk: int = STREAM_CHUNK):
        self.ws = ws
        self.song = song
        self.chunk = chunk
        self._queue: asyncio.Queue[bytes | None] = asyncio.Queue(maxsize=64)
        self._stop = asyncio.Event()
        self._proc: asyncio.subprocess.Process | None = None
        self._producer_task: asyncio.Task | None = None
        self._consumer_task: asyncio.Task | None = None
        self.total_bytes = 0

    async def start(self):
        m3u8_url = getattr(self.song, "url", None)
        if not m3u8_url:
            raise RuntimeError("VK song has no .url (m3u8)")

        logger.info(f"VK стрим: {self.song.artist} — {self.song.title}")
        logger.info(f"VK m3u8: {m3u8_url[:120]}...")

        self._proc = await asyncio.create_subprocess_exec(
            FFMPEG,
            "-loglevel", "warning",
            "-re",                          # <-- ВОТ ЭТО
            "-user_agent", USER_AGENT,
            "-headers", "Accept: */*\r\n",
            "-reconnect", "1",
            "-reconnect_streamed", "1",
            "-reconnect_delay_max", "5",
            "-i", m3u8_url,
            "-vn",
            "-acodec", "pcm_s16le",
            "-ar", str(MIC_RATE), "-ac", "1",
            "-f", "s16le", "pipe:1",
            stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE,
        )

        await self.ws.send(json.dumps({"type": "start", "kind": "pcm_raw"}))
        await send_emotion(self.ws, "music")

        self._producer_task = asyncio.create_task(self._producer())
        self._consumer_task = asyncio.create_task(self._consumer())

    async def _producer(self):
        """Читает ffmpeg.stdout и кладёт чанки в очередь."""
        assert self._proc and self._proc.stdout
        try:
            while not self._stop.is_set():
                data = await self._proc.stdout.read(self.chunk)
                if not data:
                    break
                await self._queue.put(data)
        except asyncio.CancelledError:
            pass
        except Exception as e:
            logger.error(f"producer error: {e}")
        finally:
            await self._queue.put(None)  # сигнал конца

    async def _consumer(self):
        """Достаёт из очереди и шлёт в WS. Преффетч + jitter-буфер."""
        prebuffer = bytearray()
        started = False
        try:
            while not self._stop.is_set():
                data = await self._queue.get()
                if data is None:
                    # конец потока — досылаем преффетч, если ещё не стартовали
                    if not started and prebuffer:
                        await self._send(bytes(prebuffer))
                        prebuffer.clear()
                        started = True
                    break

                if not started:
                    prebuffer.extend(data)
                    if len(prebuffer) >= PREBUFFER_BYTES:
                        await self._send(bytes(prebuffer))
                        prebuffer.clear()
                        started = True
                    continue

                await self._send(data)
        except asyncio.CancelledError:
            pass
        except websockets.exceptions.ConnectionClosed:
            logger.info("Клиент отключился во время стрима")
            self._stop.set()
        except Exception as e:
            logger.error(f"consumer error: {e}")
            self._stop.set()

    async def _send(self, data: bytes):
        try:
            await self.ws.send(data)
            self.total_bytes += len(data)
        except websockets.exceptions.ConnectionClosed:
            self._stop.set()
            raise

    async def stop(self):
        if self._stop.is_set() and self._proc is None:
            return
        self._stop.set()

        for t in (self._producer_task, self._consumer_task):
            if t and not t.done():
                t.cancel()
                try:
                    await t
                except (asyncio.CancelledError, Exception):
                    pass

        if self._proc and self._proc.returncode is None:
            self._proc.terminate()
            try:
                await asyncio.wait_for(self._proc.wait(), timeout=5)
            except asyncio.TimeoutError:
                self._proc.kill()
                await self._proc.wait()

        if self._proc and self._proc.stderr:
            try:
                err = await self._proc.stderr.read()
                if err:
                    logger.error(f"ffmpeg stderr: {err.decode(errors='ignore')[:1000]}")
            except Exception:
                pass

        try:
            await self.ws.send(json.dumps({"type": "end"}))
        except Exception:
            pass

        logger.info(
            f"PCM-стрим завершён, отправлено {self.total_bytes} байт "
            f"({self.total_bytes / PCM_BYTES_PER_SEC:.1f} сек)"
        )


# ==================== ПОГОДА ====================
async def get_weather(city: str) -> str:
    session = await get_http_session()
    try:
        eng_city = await ask_gpt(
            f"НАПИШИ ОДНИМ СЛОВОМ НАЗВАНИЕ ГОРОДА {city} НА АНГЛИЙСКОМ ЯЗЫКЕ БЕЗ НИЧЕГО."
        )
        async with session.get(
            f"{GEO_API_URL}?name={eng_city}&count=1&language=ru",
            timeout=aiohttp.ClientTimeout(total=15),
        ) as resp:
            geo = await resp.json()
            if not geo.get("results"):
                return f"Не нашёл город {city}."
            lat = geo["results"][0]["latitude"]
            lon = geo["results"][0]["longitude"]
            name = geo["results"][0]["name"]

        async with session.get(
            f"{WEATHER_API_URL}?latitude={lat}&longitude={lon}"
            f"&current=temperature_2m,relative_humidity_2m,"
            f"apparent_temperature,weather_code,wind_speed_10m"
            f"&timezone=auto",
            timeout=aiohttp.ClientTimeout(total=15),
        ) as resp:
            data = await resp.json()
            cur = data.get("current", {})
            desc = {
                0: "ясно", 1: "преимущественно ясно", 2: "переменная облачность",
                3: "пасмурно", 45: "туман", 48: "изморозь", 51: "лёгкая морось",
                53: "морось", 55: "сильная морось", 61: "небольшой дождь",
                63: "дождь", 65: "сильный дождь", 71: "небольшой снег",
                73: "снег", 75: "сильный снег", 80: "ливень", 81: "сильный ливень",
                82: "очень сильный ливень", 95: "гроза", 96: "гроза с градом",
                99: "сильная гроза с градом",
            }.get(cur.get("weather_code"), "неизвестно")
            return (
                f"В {name} сейчас {cur.get('temperature_2m')}°C "
                f"(ощущается как {cur.get('apparent_temperature')}°C), "
                f"{desc}, влажность {cur.get('relative_humidity_2m')}%, "
                f"ветер {cur.get('wind_speed_10m')} км/ч."
            )
    except Exception as e:
        logger.error(f"Погода ошибка: {e}")
        return "Не удалось получить погоду."


# ==================== ТВ ====================
async def _tv_send(ip: str, instruction: str, **extra) -> bool:
    """Асинхронная отправка команды на шлюз (не блокирует event loop)."""
    msg = {"instruction": instruction, **extra}
    payload = {"ip": ip, "message": json.dumps(msg, ensure_ascii=False)}

    def _do():
        import requests
        try:
            r = requests.post(
                "https://127.0.0.1:1203/api/to_ip",
                json=payload,
                verify=False,
                timeout=10,
            )
            if r.status_code != 200:
                logger.error(f"[TV] gateway HTTP {r.status_code}: {r.text[:200]}")
                return False
            data = r.json()
            if not data.get("ok"):
                logger.error(f"[TV] gateway error: {data}")
                return False
            return True
        except Exception as e:
            logger.error(f"[TV] gateway request failed: {e}")
            return False

    return await asyncio.to_thread(_do)


async def control_tv(ip: str, command: str) -> str:
    c = command.lower()

    simple = [
        (("громче", "volume up"), "volume_up", "Громкость увеличена."),
        (("тише", "volume down"), "volume_down", "Громкость уменьшена."),
        (("выключи звук", "mute"), "volume_mute", "Звук выключен."),
        (("включи звук", "unmute"), "volume_unmute", "Звук включён."),
        (("пауза", "pause"), "pause", "Пауза."),
        (("воспроизведи", "play"), "play", "Воспроизведение."),
        (("стоп", "stop"), "stop", "Остановлено."),
        (("следующ", "next"), "next", "Следующий."),
        (("предыдущ", "previous"), "previous", "Предыдущий."),
        (("вниз", "down"), "dpad_down", "Листаю вниз."),
        (("вверх", "up"), "dpad_up", "Листаю вверх."),
        (("влево", "left"), "dpad_left", "Влево."),
        (("вправо", "right"), "dpad_right", "Вправо."),
        (("ок", "ok", "выбери"), "dpad_center", "Ок."),
        (("назад", "back"), "back", "Назад."),
        (("домой", "home", "главн"), "home", "На главный экран."),
        (("меню", "menu"), "menu", "Меню."),
    ]
    for keys, instr, reply in simple:
        if any(k in c for k in keys):
            await _tv_send(ip, instr)
            return reply

    app_map = {
        "youtube": "com.google.android.youtube.tv",
        "кинопоиск": "ru.kinopoisk.tv",
        "ivi": "ru.ivi.client",
        "netflix": "com.netflix.ninja",
    }
    for name, pkg in app_map.items():
        if name in c:
            await _tv_send(ip, "open_app", package=pkg)
            return f"Открываю {name}."

    return "Неизвестная команда для ТВ."


# ==================== ОТПРАВКА WAV ====================
async def send_wav(ws, wav_bytes: bytes, chunk: int = 4096):
    if not wav_bytes:
        await ws.send(json.dumps({"type": "error", "msg": "TTS пустой"}))
        return
    logger.info(f"TTS: отправляю {len(wav_bytes)} байт WAV на ESP32")
    await ws.send(json.dumps({"type": "start", "kind": "audio"}))
    for i in range(0, len(wav_bytes), chunk):
        await ws.send(wav_bytes[i:i + chunk])
    await ws.send(json.dumps({"type": "end"}))


# ==================== ОБРАБОТЧИК ====================
async def handler(websocket: ServerConnection):
    logger.info("Клиент подключился")
    audio_buffer = bytearray()
    is_recording = False
    current_stream: MusicStream | None = None

    async def stop_current_stream():
        nonlocal current_stream
        if current_stream is not None:
            try:
                await current_stream.stop()
            except Exception as e:
                logger.error(f"stop stream error: {e}")
            current_stream = None

    try:
        async for message in websocket:
            if isinstance(message, str):
                try:
                    data = json.loads(message)
                except json.JSONDecodeError:
                    await websocket.send("Ты не отправил корректный json.")
                    continue

                t = data.get("type", "")

                if t == "wifi_debug":
                    await websocket.send(json.dumps({
                        "type": "wifi_debug", "status": "connected",
                        "ssid": "MyWiFi", "ip": "192.168.1.50", "rssi": -45,
                    }))
                    continue

                if t == "audio_start":
                    audio_buffer = bytearray()
                    is_recording = True
                    logger.info("audio_start: запись начата")
                    await websocket.send(json.dumps({"type": "status", "msg": "Слушаю..."}))
                    continue

                if t == "audio_end" and is_recording:
                    is_recording = False
                    total = len(audio_buffer)
                    logger.info(
                        f"audio_end: получено {total} байт PCM "
                        f"({total / PCM_BYTES_PER_SEC:.2f} сек)"
                    )
                    await websocket.send(json.dumps({"type": "status", "msg": "Распознаю..."}))

                    text = await recognize_speech(bytes(audio_buffer))
                    if not text:
                        logger.warning("STT вернул пусто")
                        await send_emotion(websocket, "sad")
                        await websocket.send(json.dumps({"type": "error", "msg": "Не расслышал."}))
                        continue

                    logger.info(f"Распознано: «{text}»")
                    await websocket.send(json.dumps({"type": "transcript", "text": text}))

                    tl = text.lower()

                    # Остановка музыки / ТВ-стоп
                    if tl.strip() in ("стоп", "stop", "остановись", "тихо"):
                        await stop_current_stream()
                        await send_emotion(websocket, "neutral")
                        await websocket.send(json.dumps({"type": "answer", "text": "Остановил."}))
                        continue

                    if "погода" in tl or "weather" in tl:
                        city = "Москва"
                        words = tl.split()
                        for i, w in enumerate(words):
                            if w in ("в", "in") and i + 1 < len(words):
                                city = words[i + 1].capitalize()
                                break
                        response = await get_weather(city)
                        await send_emotion(websocket, "think")

                    elif any(k in tl for k in (
                        "громче", "тише", "выключи звук", "включи звук",
                        "volume up", "volume down", "mute", "unmute",
                        "пауза", "pause", "воспроизведи", "play", "стоп", "stop",
                        "следующ", "next", "предыдущ", "previous",
                        "вверх", "вниз", "влево", "вправо",
                        "up", "down", "left", "right",
                        "ок", "ok", "выбери", "назад", "back",
                        "домой", "home", "главн", "меню", "menu",
                        "youtube", "кинопоиск", "ivi", "netflix",
                        "кабельное",
                    )):
                        # если это «стоп» — сначала гасим музыку
                        if tl.strip() in ("стоп", "stop"):
                            await stop_current_stream()
                        ip = websocket.remote_address[0]
                        response = await control_tv(ip, tl)
                        await send_emotion(websocket, "like")

                    elif "композиция" in tl or "play" in tl or "включи" in tl:
                        await stop_current_stream()

                        song_name = tl
                        for trigger in ("композиция", "play", "включи"):
                            if song_name.startswith(trigger):
                                song_name = song_name[len(trigger):].strip()
                                break

                        if not song_name:
                            await send_emotion(websocket, "sad")
                            await websocket.send(json.dumps({"type": "error", "msg": "Что включить?"}))
                            continue

                        song = await vk_search_first(song_name)
                        if not song:
                            await send_emotion(websocket, "sad")
                            wav_bytes = await tts_to_wav_bytes("Трек не найден.", "ru")
                            await send_wav(websocket, wav_bytes)
                            continue

                        response = f"Включаю {song.artist} — {song.title}."
                        logger.info(f"Нашёл трек: {song.artist} — {song.title}")

                        await send_emotion(websocket, "music")
                        await websocket.send(json.dumps({"type": "answer", "text": response}))

                        # TTS озвучка — параллельно со стартом стрима.
                        # Сначала шлём TTS, потом стрим, чтобы клиент не ждал.
                        try:
                            wav_bytes = await tts_to_wav_bytes(response, "ru")
                            await send_wav(websocket, wav_bytes)
                        except Exception as e:
                            logger.error(f"TTS ошибка: {e}")

                        try:
                            stream = MusicStream(websocket, song)
                            current_stream = stream
                            await stream.start()
                        except Exception as e:
                            logger.error(f"Стрим ошибка: {e}")
                            await websocket.send(json.dumps({
                                "type": "error", "msg": "Не удалось воспроизвести."
                            }))
                            current_stream = None
                        continue

                    else:
                        response = await ask_gpt(text)
                        await send_emotion(websocket, detect_emotion(response))

                    logger.info(f"Ответ: «{response[:120]}...»")
                    await websocket.send(json.dumps({"type": "answer", "text": response}))

                    try:
                        wav_bytes = await tts_to_wav_bytes(response, "ru")
                        await send_wav(websocket, wav_bytes)
                    except Exception as e:
                        logger.error(f"TTS ошибка: {e}")
                        await websocket.send(json.dumps({"type": "end"}))
                    continue

                if t == "text":
                    user_text = data.get("text", "")
                    if user_text:
                        response = await ask_gpt(user_text)
                        await send_emotion(websocket, detect_emotion(response))
                        await websocket.send(json.dumps({"type": "answer", "text": response}))
                        try:
                            wav_bytes = await tts_to_wav_bytes(response, "ru")
                            await send_wav(websocket, wav_bytes)
                        except Exception as e:
                            logger.error(f"TTS ошибка: {e}")
                            await websocket.send(json.dumps({"type": "end"}))
                    continue

            elif isinstance(message, bytes) and is_recording:
                audio_buffer.extend(message)

    except websockets.exceptions.ConnectionClosed:
        logger.info("Клиент отключился")
    except Exception as e:
        logger.exception(f"Ошибка в handler: {e}")
    finally:
        await stop_current_stream()


# ==================== ЗАПУСК ====================
async def main():
    ssl_context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ssl_context.load_cert_chain(
        certfile='enter here',
        keyfile='enter here',
    )
    async with websockets.serve(
        handler, "0.0.0.0", 5000,
        max_size=8 * 1024 * 1024,
        ping_interval=20,
        ping_timeout=60,
        ssl=ssl_context,
    ):
        logger.info("WS-сервер запущен на wss://0.0.0.0:5000/")
        try:
            await asyncio.Future()
        finally:
            if _http_session and not _http_session.closed:
                await _http_session.close()


if __name__ == "__main__":
    asyncio.run(main())
