# Charlie Voice Assistant — Server

Python-сервер для DIY голосового ассистента **Charlie** на ESP32-S3.

Принимает PCM-аудио по WebSocket, распознаёт речь (STT), генерирует ответ (GPT),
озвучивает (TTS), стримит музыку из VK и управляет Android TV.

**Автор:** [florestdev](https://github.com/florestdev) · **Сайт:** [florest.dev](https://florest.dev)

---

## ✨ Что умеет

- 🎤 **STT** — PCM 16 kHz mono → WAV → `gpt.florest.dev/api/stt`
- 🤖 **GPT** — краткие ответы без Markdown (`gpt.florest.dev/api/chat/completions/create`)
- 🔊 **TTS** — текст → WAV (`gpt.florest.dev/api/tts`) → стрим на ESP32
- 🎵 **VK Music** — поиск трека через `vkpymusic`, поток m3u8 → ffmpeg → PCM → WebSocket
- 🌤️ **Погода** — Open-Meteo (геокодинг + текущая погода)
- 📺 **Android TV** — управление по локальному шлюзу (`https://127.0.0.1:1203/api/to_ip`)
- 🎭 **Эмоции** — по ключевым словам ответа отправляет `{"type":"emotion", ...}` на ESP32
- 🔐 **TLS** — WebSocket работает через `wss://` (сертификаты `fullchain1.pem` / `privkey1.pem`)

---

## 📦 Установка

### 1. Python-зависимости

```bash
python -m venv .venv
# Windows:
.venv\Scripts\activate
# Linux/macOS:
source .venv/bin/activate

pip install -r requirements.txt
```

### 2. FFmpeg

Скачайте сборку с [ffmpeg.org](https://ffmpeg.org/download.html) (или gyan.dev) и укажите путь
в переменной `FFMPEG` в начале `server.py`:

```python
FFMPEG = 'твой путь'
```

Для Linux/macOS достаточно `ffmpeg` из PATH — замените строку на `"ffmpeg"`.

### 3. VK-сессия

`vkpymusic` читает конфиг из `Service.parse_config()`. Убедитесь, что у вас есть
валидная VK-сессия (cookie/token), иначе поиск треков вернёт ошибку.

### 4. TLS-сертификаты

Положите рядом с `server.py`:

```
fullchain1.pem
privkey1.pem
```

Для локального теста можно сгенерировать self-signed:

```bash
openssl req -x509 -newkey rsa:2048 -nodes \
  -keyout privkey1.pem -out fullchain1.pem -days 365 \
  -subj "/CN=192.168.0.177"
```

> ⚠️ Прошивка ESP32 проверяет `ISRG Root X1`. Для self-signed нужно либо
> отключить проверку в прошивке, либо использовать сертификат от доверенного CA.

### 5. Запуск

```bash
python server.py
```

Сервер слушает `wss://192.168.0.177:5000/` — поправьте IP в `main()` под свою сеть.

---

## 🔌 WebSocket-протокол

### От ESP32 → сервер

| Тип | Пример | Описание |
|---|---|---|
| `audio_start` | `{"type":"audio_start"}` | Начало записи |
| `audio_end` | `{"type":"audio_end"}` | Конец записи |
| `text` | `{"type":"text","text":"привет"}` | Текстовый запрос (без голоса) |
| **binary** | PCM 16 kHz mono 16-bit | Аудио во время записи |

### От сервера → ESP32

| Тип | Пример | Описание |
|---|---|---|
| `status` | `{"type":"status","msg":"Слушаю..."}` | Статус на OLED |
| `transcript` | `{"type":"transcript","text":"..."}` | Распознанный текст |
| `answer` | `{"type":"answer","text":"..."}` | Текст ответа |
| `emotion` | `{"type":"emotion","emotion":"joy"}` | Эмоция для OLED/RGB |
| `start` | `{"type":"start","kind":"audio"}` | Начало WAV (TTS) |
| `start` | `{"type":"start","kind":"pcm_raw"}` | Начало PCM (музыка) |
| `end` | `{"type":"end"}` | Конец аудио |
| `error` | `{"type":"error","msg":"..."}` | Ошибка |
| **binary** | WAV / PCM-чанки | Аудиоданные |

---

## 🎵 Как работает стрим музыки

```
VK m3u8 ──► ffmpeg (-re) ──► PCM 16 kHz mono ──► asyncio.Queue
                                                      │
                                    ┌─────────────────┘
                                    ▼
                          prebuffer (300 мс)
                                    │
                                    ▼
                          WebSocket binary chunks
                                    │
                                    ▼
                              ESP32 I2S amp
```

- `-re` заставляет ffmpeg читать в реальном времени — не переполняет буфер.
- `PREBUFFER_BYTES` (≈300 мс) — защита от underrun в начале.
- `STREAM_CHUNK = 4096` — ~128 мс PCM на чанк.
- При `стоп`/`stop`/`тихо` стрим корректно гасится и шлётся `{"type":"end"}`.

---

## 📺 Управление Android TV

Команды отправляются на локальный шлюз `https://127.0.0.1:1203/api/to_ip`
с `verify=False` (self-signed). Поддерживаются:

- Громкость: `громче`, `тише`, `выключи звук`, `включи звук`
- Медиа: `пауза`, `воспроизведи`, `стоп`, `следующ`, `предыдущ`
- Навигация: `вверх`, `вниз`, `влево`, `вправо`, `ок`, `назад`, `домой`, `меню`
- Приложения: `youtube`, `кинопоиск`, `ivi`, `netflix`

IP клиента берётся из `websocket.remote_address[0]`.

---

## 🎭 Эмоции

Определяются по ключевым словам в ответе GPT (`detect_emotion`):

| Эмоция | Триггеры (пример) |
|---|---|
| `music` | музык, песн, трек, play |
| `heart` | любл, обожа, сердц |
| `like` | нравится, класс, супер |
| `dislike` | не нрав, плохо, ужасн |
| `joy` | рад, весел, ура |
| `sad` | груст, жаль, печаль |
| `angry` | злит, бесит, ненавиж |
| `think` | думаю, возможно, наверное |

---

## 🐛 Отладка

- Логи в консоль: `[STT]`, `[GPT]`, `[TTS]`, `[VK]`, `[TV]`, `[PCM]`.
- Если STT возвращает пусто — проверьте, что PCM приходит 16 kHz mono 16-bit.
- Если ffmpeg падает — смотрите `ffmpeg stderr` в логах (выводится при `stop()`).
- Если TTS возвращает не `audio/*` — проверьте `TTS_URL` и параметр `text`.

---

## ⚠️ Известные ограничения

- `FFMPEG` — жёстко заданный путь, поправьте под свою ОС.
- IP `192.168.0.177` в `main()` — замените на свой.
- VK-сессия должна быть валидной, иначе поиск треков не работает.
- TLS-сертификаты должны быть доверенными для ESP32 (или проверка отключена в прошивке).
- `requests` используется для TTS и TV-шлюза в `asyncio.to_thread` — блокирующие вызовы не мешают event loop, но требуют установленного `requests`.

---

## 📜 Лицензия

MIT

---
- [websockets](https://websockets.readthedocs.io/) — WebSocket-сервер
- [aiohttp](https://docs.aiohttp.org/) — HTTP-клиент
```
