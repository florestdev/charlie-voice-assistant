# Charlie Voice Assistant 🎙️

DIY голосовой ассистент на ESP32-S3 с wake-word (ESP-SR), потоковой музыкой из VK, TTS-ответами, OLED-дисплеем, RGB-подсветкой и управлением по BLE.

**Автор:** [florestdev](https://github.com/florestdev) · **Сайт:** [florest.dev](https://florest.dev)

---

## ✨ Возможности

- 🗣️ **Wake-word** на базе Espressif ESP-SR (WakeNet) — не нужно нажимать кнопки
- 🎧 **Потоковое воспроизведение музыки** из VK (m3u8 → ffmpeg → PCM → WebSocket → I2S)
- 🤖 **GPT-ответы** и **TTS** через собственный API (`gpt.florest.dev`)
- 🎨 **OLED-дисплей** (128×64, SSD1306): часы, статус WiFi/WS/BLE, эмоции-иконки
- 🌈 **RGB-подсветка** (WS2812): индикация состояния, пульсация при записи, радуга при воспроизведении
- 📡 **BLE-провижининг**: передача SSID/пароля с телефона, после подключения BLE отключается и освобождает RAM
- 🔐 **TLS** (ISRG Root X1) для защищённого WebSocket-соединения
- 🎚️ **Управление громкостью** по WebSocket (`{"type":"volume","value":N}`)
- 🎭 **Эмоции** от сервера (`music`, `heart`, `joy`, `sad`, `angry`, `think`, …) — отображаются на OLED и RGB
- 🧠 **DSP**: DC-фильтр, high-pass, soft-clip, fade-in/out, PSRAM-буферы
- 🔊 **Аудио-выход** I2S + усилитель (AMP_SD)

---

## 🧱 Архитектура

```
┌─────────────┐   BLE (SSID/Pass)   ┌──────────────┐
│  Android    │ ──────────────────► │              │
│  приложение │                     │   ESP32-S3   │
└─────────────┘                     │              │
                                    │  WakeNet     │
┌─────────────┐   WebSocket (TLS)   │  I2S mic     │
│  server.py  │ ◄─────────────────► │  I2S amp     │
│  (Python)   │   PCM / JSON        │  OLED + RGB  │
└──────┬──────┘                     └──────────────┘
       │
       ├─► STT  (gpt.florest.dev/api/stt)
       ├─► GPT  (gpt.florest.dev/api/chat/completions/create)
       ├─► TTS  (gpt.florest.dev/api/tts)
       └─► VK Music (vkpymusic) → ffmpeg → PCM stream
```

### Поток данных

1. **Пробуждение** — WakeNet ловит ключевое слово с микрофона.
2. **Запись** — 4 секунды PCM (16 kHz, mono, 16 бит) отправляются на сервер.
3. **Распознавание** — сервер шлёт WAV в STT, получает текст.
4. **Ответ** — GPT генерирует ответ → TTS возвращает WAV → сервер стримит его клиенту.
5. **Музыка** — по запросу сервер ищет трек в VK, запускает ffmpeg и стримит PCM-чанки.
6. **Эмоции** — сервер шлёт `{"type":"emotion", ...}`, ESP32 рисует иконку и меняет RGB.

---

## 📁 Структура репозитория

```
.
├── ai_assistant.ino          # Прошивка ESP32-S3 (основная, v3)
├── ai_assistant_old.stable.ino  # Предыдущая стабильная версия (без ESP-SR)
├── server.py                 # Python-сервер: WebSocket + STT/GPT/TTS/VK
└── README.md
```

---

## 🛠️ Железо

| Компонент | Назначение |
|---|---|
| **ESP32-S3** (с PSRAM) | MCU |
| **INMP441 / ICS-43434** (I2S mic) | Микрофон |
| **MAX98357A** (I2S amp) | Усилитель + динамик |
| **SSD1306** 128×64 (I2C) | OLED-дисплей |
| **WS2812** (1 шт.) | RGB-подсветка |
| Кнопка/питание | — |

### Распиновка (v3, `ai_assistant.ino`)

| Сигнал | GPIO |
|---|---|
| RGB_PIN | 48 |
| AMP_SD | 47 |
| I2S_BCLK_OUT | 45 |
| I2S_LRC_OUT | 9 |
| I2S_DIN_OUT | 40 |
| I2S_SCK_IN | 11 |
| I2S_WS_IN | 15 |
| I2S_SD_IN | 13 |
| MIC_LR_SELECT | 4 |
| OLED SDA | 17 |
| OLED SCL | 18 |
| OLED_PWR_PIN | 21 |

> В старой версии (`ai_assistant_old.stable.ino`) распиновка отличается — см. `#define` в начале файла.

---

## 🚀 Быстрый старт

### 1. Прошивка ESP32

Требуется **Arduino IDE** (или PlatformIO) с установленным ядром **ESP32 Arduino Core 3.x** и библиотеками:

- `WebSocketsClient` (Links2004/arduinoWebSockets)
- `ArduinoJson` (v7)
- `NimBLE-Arduino` (v2)
- `Adafruit GFX` + `Adafruit SSD1306`
- **ESP-SR** (входит в ESP-IDF; для Arduino — через компонент `esp-sr`)

Также нужны модели WakeNet в разделе `model` (см. `esp_srmodel_init("model")`).

**Сборка:**
```
Arduino IDE → Board: ESP32S3 Dev Module
PSRAM: OPI PSRAM
Partition Scheme: ESP32 SR 16 MB
```

Прошейте `ai_assistant.ino`.

### 2. Настройка сервера

```bash
pip install aiohttp websockets vkpymusic requests
python server.py
```

> ⚠️ В `server.py` поправьте путь к `ffmpeg.exe` под вашу систему (переменная `FFMPEG`).

Сервер слушает WebSocket на порту `5000` (в прошивке — `assistant.florest.dev:5000`). Для локального теста замените `WS_HOST` в прошивке на IP вашей машины.

### 3. Передача WiFi-креденшелов

1. Включите ESP32 — на OLED появится `BLE advertising`.
2. Подключитесь с телефона/ПК к устройству **Charlie-Assistant**.
3. Запишите в характеристику `87654321-4321-4321-4321-cba987654321` JSON:
   ```json
   {"ssid": "MyWiFi", "password": "secret"}
   ```
4. ESP32 подключится к WiFi, синхронизирует время (NTP), установит WebSocket-соединение и **отключит BLE** (освобождая RAM).

---

## 📱 Клиенты

- **Android:** [FlorestDevAndroid/CharlieAudio](https://github.com/FlorestDevAndroid/CharlieAudio)
- **Android TV:** [FlorestDevAndroid/Charlie-TV-Audio](https://github.com/FlorestDevAndroid/Charlie-TV-Audio)
---

## 🔌 WebSocket-протокол

### От сервера к ESP32

| Тип | Пример | Описание |
|---|---|---|
| `emotion` | `{"type":"emotion","emotion":"joy"}` | Эмоция для OLED/RGB |
| `volume` | `{"type":"volume","value":180}` | Громкость (0–256) |
| `answer` | `{"type":"answer"}` | Начало ответа |
| `transcript` | `{"type":"transcript"}` | Распознанный текст |
| `status` / `error` | `{"type":"status","msg":"..."}` | Статус на дисплей |
| `start` | `{"type":"start","kind":"audio"}` | Начало WAV-стрима (TTS) |
| `start` | `{"type":"start","kind":"pcm_raw"}` | Начало PCM-стрима (музыка) |
| `end` | `{"type":"end"}` | Конец аудио |
| **binary** | WAV / PCM-чанки | Аудиоданные |

### От ESP32 к серверу

| Тип | Описание |
|---|---|
| `audio_start` | Начало записи |
| `audio_end` | Конец записи |
| **binary** | PCM 16 kHz mono 16-bit |

---

## 🧠 ESP-SR WakeNet

Прошивка использует `AFE_TYPE_SR` + `AFE_MODE_LOW_COST` с включёнными `wakenet_init` и `vad_init`. Модель инициализируется из раздела `model`:

```cpp
srmodel_list_t *models = esp_srmodel_init("model");
afe_config_t *cfg = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
```

Убедитесь, что в проекте присутствуют бинарники моделей WakeNet (например, `wn9_hilexin` для русского/английского).

---

## 🎛️ Настройка

Основные константы в `ai_assistant.ino`:

| Константа | По умолчанию | Описание |
|---|---|---|
| `SAMPLE_RATE` | 16000 | Частота микрофона |
| `RECORD_SECONDS` | 4 | Длина записи |
| `WAKE_COOLDOWN_MS` | 1500 | Пауза после воспроизведения |
| `EMOTION_HOLD_MS` | 6000 | Время показа эмоции |
| `VOLUME_DEFAULT` | 128 | Громкость (0–256) |
| `AUDIO_RING_SIZE` | 64 KB | Ring buffer аудио |
| `FADE_SAMPLES` | 320 | Длина fade-in/out |

---

## 🐛 Отладка

- **Serial 115200** — все логи: `[WW]`, `[WS]`, `[AUDIO]`, `[WAV]`, `[VK]`, `[STT]`, `[GPT]`.
- **OLED** — статус WiFi/WS/BLE, текущее действие, эмоция.
- **RGB** — цветовая индикация:
  - 🔴 пульсация — запись
  - 🌈 радуга — воспроизведение
  - 🟢 дыхание — WS подключён
  - 🔵 дыхание — WiFi подключён, WS нет
  - 🟠 дыхание — ожидание BLE-креденшелов

---

## ⚠️ Известные ограничения

- Требуется PSRAM (без неё буферы упадут в SRAM и не хватит памяти).
- `server.py` использует локальный путь к `ffmpeg.exe` — поправьте под свою ОС.
- VK-музыка требует валидной сессии (`vkpymusic.Service.parse_config`).
- TLS-сертификат `ISRG Root X1` вшит в прошивку; при смене CA обновите `root_ca`.

---

## 📜 Лицензия

MIT. FLORESTDEV.

---
