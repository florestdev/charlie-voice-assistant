#include <WiFi.h>
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <time.h>
#include <driver/i2s.h>
#include <math.h>

// ==================== PIN CONFIG ====================
#define AMP_SD        33
#define I2S_BCLK_OUT  27
#define I2S_LRC_OUT   26
#define I2S_DIN_OUT   25

#define I2S_SCK_IN    14
#define I2S_WS_IN     15
#define I2S_SD_IN     32

#define MIC_LR_SELECT 4

#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define MY_SDA 19
#define MY_SCL 18
#define OLED_ADDRESS 0x3C

// ==================== NETWORK ====================
const char* WS_HOST = "assistant.florest.dev";
const uint16_t WS_PORT = 5000;
const char* WS_PATH = "/";

// ==================== TLS CERTIFICATE ====================
static const char root_ca[] PROGMEM = R"EOF(
-----BEGIN CERTIFICATE-----
MIIEcDCCAligAwIBAgIQbI8dxyfHEX97r4U6yYD5zTANBgkqhkiG9w0BAQsFADBP
MQswCQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFy
Y2ggR3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMTAeFw0yNjA1MTMwMDAwMDBa
Fw0zMjA5MDIyMzU5NTlaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5l
dCBTZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgy
MHYwEAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0H
ttwW+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7
AlF9ItgKbppbd9/w+kHsOdx1ymgHDB/qo4H1MIHyMA4GA1UdDwEB/wQEAwIBBjAd
BgNVHSUEFjAUBggrBgEFBQcDAQYIKwYBBQUHAwIwDwYDVR0TAQH/BAUwAwEB/zAd
BgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwHwYDVR0jBBgwFoAUebRZ5nu2
5eQBc4AIiMgaWPbpm24wMgYIKwYBBQUHAQEEJjAkMCIGCCsGAQUFBzAChhZodHRw
Oi8veDEuaS5sZW5jci5vcmcvMBMGA1UdIAQMMAowCAYGZ4EMAQIBMCcGA1UdHwQg
MB4wHKAaoBiGFmh0dHA6Ly94MS5jLmxlbmNyLm9yZy8wDQYJKoZIhvcNAQELBQAD
ggIBAD2/e9frmMxNpCV03qUHegg+MV2wz9644YoXdqtH8RyWYcBO7xfjjGEXdU1e
/o0OkEFiynUCOSIk/vLLo7ttz6CPAeNlWfC0XNkoGeWgK6jjXvozBaGuGH5n0Ufo
shMeWTuURqNN5G00sSXDTBrpp2+mgvdZQjb8K11TYMA25QA+YHNfbIEL0BniAhKS
2gsnJjSzrdZLI+EZ7SEyqdR2rkjd1KutLDU+n3TFyxjniZVGur4YlhMP3mY/dV95
IruAkkjOZier6hGBdEgZXXvaCz9u9iVEadsIE75pAGL8oHV5vxdARDiotRpul1IN
/UZwzAbrfUFcw1HkAcYD/mlZfnQ2ieCF2MS7j3Vhv7JPDKp45fmykmzYNSrumRW0
upFFKDBOoF7hsOb7oLyHS+Uft6jOUfOrogj8YUx38hKb2K20r42OgsSdDdxdeYWc
MS3Sb6mwJeSZEYxJ2gaXnDSPaKhhrNkYwljyVQyr4Nq+MEJytXNTnHqaAcrNwZlV
pcJL1KBnMrMjP7eanvUwL3FYj3cF17jtboLt7gLoi4+2rWZFvn+w54jmd/FIuhhZ
cEaU/wvU6BUNMtcVquVGHp7itQeDth5j+XL3j4WJ2SABwzUl6OeYdgpIt/ITZa+p
TT0mQ/r5XyA4MEAiabn7XJjvCERlF2dcn2wqJw+CreTkkQ2R
-----END CERTIFICATE-----
)EOF";

// ==================== AUDIO ====================
#define SAMPLE_RATE       16000
#define RECORD_SECONDS    4
#define WAV_HEADER_MAX    1024

// ==================== WAKE BY LOUD SOUND ====================
#define WAKE_RMS_THRESHOLD   15000
#define WAKE_CONFIRM_MS      60
#define WAKE_COOLDOWN_MS     1500

// ==================== EMOTION ====================
#define EMOTION_HOLD_MS      6000
#define EMOTION_BLINK_MS     400

// ==================== GLOBALS ====================
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
WebSocketsClient wsClient;

NimBLEServer* pServer = nullptr;
NimBLECharacteristic* pWifiChar = nullptr;
NimBLECharacteristic* pStatusChar = nullptr;
bool bleConnected = false;
bool bleKilled = false;

bool wifiConnected = false;
bool wsConnected = false;
bool wsStarted = false;
bool recording = false;

String wifiSsid, wifiPassword;

static int32_t rec_raw[256 * 2];
static int16_t rec_pcm[256];
static int32_t wake_raw[256 * 2];

// ==================== EMOTION STATE ====================
static String   emotionName = "neutral";
static unsigned long emotionAt = 0;
static bool     emotionActive = false;

// ==================== WAV STREAMER STATE ====================
struct WavStreamer {
    bool active = false;
    uint8_t header[WAV_HEADER_MAX];
    size_t headerLen = 0;
    bool headerParsed = false;
    uint32_t dataRemaining = 0;
    uint32_t sampleRate = 44100;
    uint16_t channels = 2;
    uint16_t bits = 16;
};
static WavStreamer wav;

// ==================== PCM RAW STREAMER STATE ====================
struct PcmStreamer {
    bool active = false;
    uint32_t sampleRate = 16000;
    uint16_t bits = 16;
    uint16_t channels = 1;
};
static PcmStreamer pcmRaw;

static unsigned long lastPlaybackEnd = 0;
static bool i2sOutputInstalled = false;

void handleJsonMessage(const char* text, size_t len);

// ==================== TIME ====================
static const long TZ_OFFSET_SEC = 10800;

// ==================== WIFI STATE MACHINE ====================
enum WifiState { WIFI_IDLE, WIFI_CONNECTING, WIFI_NTP, WIFI_WS_START, WIFI_FAILED };
static volatile WifiState wifiState = WIFI_IDLE;
static volatile bool wifiCredsReady = false;
static String pendingSsid, pendingPass;
static unsigned long wifiStateStart = 0;
static int ntpTries = 0;

// ==================== MIC L/R SELECT ====================
static inline void setupMicLRSelect() {
    pinMode(MIC_LR_SELECT, OUTPUT);
    digitalWrite(MIC_LR_SELECT, LOW);
}

// ==================== I2S OUTPUT (AMP) ====================
bool setupI2SOutput(uint32_t rate = 44100, uint16_t bits = 16, uint16_t ch = 2) {
    if (i2sOutputInstalled) {
        i2s_stop(I2S_NUM_0);
        i2s_driver_uninstall(I2S_NUM_0);
        i2sOutputInstalled = false;
    }

    i2s_config_t cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = rate,
        .bits_per_sample = (i2s_bits_per_sample_t)bits,
        .channel_format = (ch == 1) ? I2S_CHANNEL_FMT_ONLY_LEFT : I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 512,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };
    i2s_pin_config_t pins = {
        .bck_io_num = I2S_BCLK_OUT,
        .ws_io_num = I2S_LRC_OUT,
        .data_out_num = I2S_DIN_OUT,
        .data_in_num = I2S_PIN_NO_CHANGE
    };

    esp_err_t err = i2s_driver_install(I2S_NUM_0, &cfg, 0, NULL);
    if (err != ESP_OK) {
        Serial.printf("[I2S OUT] driver_install failed: %d\n", (int)err);
        return false;
    }
    i2sOutputInstalled = true;

    err = i2s_set_pin(I2S_NUM_0, &pins);
    if (err != ESP_OK) {
        Serial.printf("[I2S OUT] set_pin failed: %d\n", (int)err);
        i2s_driver_uninstall(I2S_NUM_0);
        i2sOutputInstalled = false;
        return false;
    }

    i2s_zero_dma_buffer(I2S_NUM_0);
    i2s_start(I2S_NUM_0);
    pinMode(AMP_SD, OUTPUT);
    digitalWrite(AMP_SD, HIGH);
    return true;
}

void stopI2SOutput() {
    if (!i2sOutputInstalled) return;
    i2s_stop(I2S_NUM_0);
    i2s_driver_uninstall(I2S_NUM_0);
    i2sOutputInstalled = false;
}

// ==================== I2S MIC ====================
void setupI2SMic() {
    setupMicLRSelect();

    i2s_config_t cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX),
        .sample_rate = SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_32BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 8,
        .dma_buf_len = 1024,
        .use_apll = false,
        .tx_desc_auto_clear = false,
        .fixed_mclk = 0
    };
    i2s_pin_config_t pins = {
        .bck_io_num = I2S_SCK_IN,
        .ws_io_num = I2S_WS_IN,
        .data_out_num = I2S_PIN_NO_CHANGE,
        .data_in_num = I2S_SD_IN
    };
    i2s_driver_install(I2S_NUM_1, &cfg, 0, NULL);
    i2s_set_pin(I2S_NUM_1, &pins);
    i2s_start(I2S_NUM_1);
}

void micDiagnostics() {
    int32_t buf[512];
    uint64_t sqL = 0, sqR = 0;
    size_t n = 0;
    unsigned long t0 = millis();
    while (millis() - t0 < 1000) {
        size_t br = 0;
        if (i2s_read(I2S_NUM_1, buf, sizeof(buf), &br, 100) != ESP_OK) continue;
        size_t frames = br / 8;
        for (size_t i = 0; i < frames; i++) {
            int16_t l = (int16_t)((uint32_t)buf[i * 2]     >> 16);
            int16_t r = (int16_t)((uint32_t)buf[i * 2 + 1] >> 16);
            sqL += (int32_t)l * l;
            sqR += (int32_t)r * r;
            n++;
        }
    }
    if (n == 0) return;
    Serial.printf("[MIC] L_rms=%u R_rms=%u frames=%u (using LEFT)\n",
                  (unsigned)sqrt((double)sqL / n),
                  (unsigned)sqrt((double)sqR / n),
                  (unsigned)n);
}

// ==================== EMOTION DRAW ====================
static void drawEmotionSmall(const String& emo, int cx, int cy, bool blinkOn) {
    if (!blinkOn && (emo == "music" || emo == "joy" || emo == "heart")) {
    }

    if (emo == "music") {
        display.drawLine(cx - 4, cy - 5, cx - 4, cy + 3, SSD1306_WHITE);
        display.drawLine(cx + 2, cy - 6, cx + 2, cy + 2, SSD1306_WHITE);
        display.drawLine(cx - 4, cy - 5, cx + 2, cy - 6, SSD1306_WHITE);
        display.fillCircle(cx - 6, cy + 4, 2, SSD1306_WHITE);
        display.fillCircle(cx + 0, cy + 3, 2, SSD1306_WHITE);
    } else if (emo == "heart") {
        display.fillCircle(cx - 3, cy - 2, 3, SSD1306_WHITE);
        display.fillCircle(cx + 3, cy - 2, 3, SSD1306_WHITE);
        display.fillTriangle(cx - 6, cy, cx + 6, cy, cx, cy + 6, SSD1306_WHITE);
    } else if (emo == "like") {
        display.fillRect(cx - 5, cy - 2, 4, 8, SSD1306_WHITE);
        display.fillRect(cx - 1, cy - 6, 7, 4, SSD1306_WHITE);
        display.fillRect(cx - 1, cy - 2, 3, 8, SSD1306_WHITE);
    } else if (emo == "dislike") {
        display.fillRect(cx - 5, cy - 6, 4, 8, SSD1306_WHITE);
        display.fillRect(cx - 1, cy + 2, 7, 4, SSD1306_WHITE);
        display.fillRect(cx - 1, cy - 6, 3, 8, SSD1306_WHITE);
    } else if (emo == "joy") {
        display.drawCircle(cx, cy, 6, SSD1306_WHITE);
        display.fillCircle(cx - 2, cy - 2, 1, SSD1306_WHITE);
        display.fillCircle(cx + 2, cy - 2, 1, SSD1306_WHITE);
        display.drawLine(cx - 2, cy + 2, cx, cy + 4, SSD1306_WHITE);
        display.drawLine(cx,     cy + 4, cx + 2, cy + 2, SSD1306_WHITE);
    } else if (emo == "sad") {
        display.drawCircle(cx, cy, 6, SSD1306_WHITE);
        display.fillCircle(cx - 2, cy - 1, 1, SSD1306_WHITE);
        display.fillCircle(cx + 2, cy - 1, 1, SSD1306_WHITE);
        display.drawLine(cx - 2, cy + 4, cx, cy + 2, SSD1306_WHITE);
        display.drawLine(cx,     cy + 2, cx + 2, cy + 4, SSD1306_WHITE);
    } else if (emo == "angry") {
        display.drawCircle(cx, cy, 6, SSD1306_WHITE);
        display.drawLine(cx - 3, cy - 3, cx - 1, cy - 1, SSD1306_WHITE);
        display.drawLine(cx + 3, cy - 3, cx + 1, cy - 1, SSD1306_WHITE);
        display.drawLine(cx - 2, cy + 4, cx, cy + 2, SSD1306_WHITE);
        display.drawLine(cx,     cy + 2, cx + 2, cy + 4, SSD1306_WHITE);
    } else if (emo == "love") {
        drawEmotionSmall("heart", cx, cy, true);
    } else if (emo == "think") {
        display.fillCircle(cx - 5, cy + 2, 1, SSD1306_WHITE);
        display.fillCircle(cx,     cy + 2, 1, SSD1306_WHITE);
        display.fillCircle(cx + 5, cy + 2, 1, SSD1306_WHITE);
    } else {
    }
}

static void drawEmotion() {
    if (!emotionActive) return;
    unsigned long dt = millis() - emotionAt;
    if (dt > EMOTION_HOLD_MS) {
        emotionActive = false;
        emotionName = "neutral";
        return;
    }
    bool blinkOn = true;
    if (emotionName == "music" || emotionName == "joy" || emotionName == "heart") {
        blinkOn = ((dt / EMOTION_BLINK_MS) % 2) == 0;
        if (!blinkOn) return;
    }

    int cx = SCREEN_WIDTH - 14;
    int cy = SCREEN_HEIGHT - 8;
    drawEmotionSmall(emotionName, cx, cy, blinkOn);
}

// ==================== DISPLAY ====================
static void drawBigTime() {
    time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    char hhmm[6];
    if (now < 100000) {
        snprintf(hhmm, sizeof(hhmm), "--:--");
    } else {
        snprintf(hhmm, sizeof(hhmm), "%02d:%02d", t.tm_hour, t.tm_min);
    }

    display.setTextSize(3);
    display.setTextColor(SSD1306_WHITE);
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(hhmm, 0, 0, &x1, &y1, &w, &h);
    int16_t x = (SCREEN_WIDTH - w) / 2;
    display.setCursor(x, 0);
    display.print(hhmm);
}

static void drawStatusLine(const char* l1) {
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 26);
    display.println("florestdev");
    display.setCursor(0, 34);
    display.println(l1 ? l1 : "");
    display.drawLine(0, 44, 127, 44, SSD1306_WHITE);
    char buf[24];
    snprintf(buf, sizeof(buf), "WiFi:%s WS:%s", wifiConnected ? "OK" : "--", wsConnected ? "OK" : "--");
    display.setCursor(0, 47); display.println(buf);
    snprintf(buf, sizeof(buf), "BLE:%s", bleKilled ? "OFF" : (bleConnected ? "CONN" : "ADV"));
    display.setCursor(0, 55); display.println(buf);
}

void updateDisplay(const char* l1) {
    display.clearDisplay();
    drawBigTime();
    drawStatusLine(l1);
    drawEmotion();
    display.display();
}

// ==================== WAV STREAMING ====================
static uint16_t readLE16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t readLE32(const uint8_t* p) {
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static bool wavBegin(uint8_t* hdr, size_t hdrLen) {
    if (hdrLen < 12 || memcmp(hdr, "RIFF", 4) != 0 ||
        memcmp(hdr + 8, "WAVE", 4) != 0) return false;

    size_t off = 12;
    bool fmtFound = false;
    size_t dataOffset = 0;
    uint32_t pcmLen = 0;
    uint16_t audioFormat = 0;

    while (off + 8 <= hdrLen) {
        const uint8_t* id = hdr + off;
        uint32_t chunkSize = readLE32(hdr + off + 4);
        size_t body = off + 8;

        if (memcmp(id, "fmt ", 4) == 0) {
            if (chunkSize < 16 || body + 16 > hdrLen) return false;
            audioFormat = readLE16(hdr + body);
            wav.channels = readLE16(hdr + body + 2);
            wav.sampleRate = readLE32(hdr + body + 4);
            wav.bits = readLE16(hdr + body + 14);
            fmtFound = true;
        } else if (memcmp(id, "data", 4) == 0) {
            dataOffset = body;
            pcmLen = chunkSize;
            break;
        }

        size_t next = body + (size_t)chunkSize + (chunkSize & 1U);
        if (next <= off || next > hdrLen) return false;
        off = next;
    }

    if (!fmtFound || dataOffset == 0 || dataOffset > hdrLen ||
        audioFormat != 1 || (wav.channels != 1 && wav.channels != 2) ||
        (wav.bits != 16) || wav.sampleRate < 8000 || wav.sampleRate > 48000) {
        Serial.printf("[PLAY] Unsupported/invalid WAV: format=%u rate=%lu ch=%u bits=%u\n",
                      audioFormat, (unsigned long)wav.sampleRate,
                      wav.channels, wav.bits);
        return false;
    }

    Serial.printf("[PLAY] WAV %lu Hz, %u ch, %u bit, %lu bytes\n",
                  (unsigned long)wav.sampleRate, wav.channels, wav.bits,
                  (unsigned long)pcmLen);

    if (!setupI2SOutput(wav.sampleRate, wav.bits, wav.channels)) return false;

    wav.dataRemaining = pcmLen;
    wav.headerParsed = true;
    wav.active = true;

    size_t available = hdrLen - dataOffset;
    size_t firstChunk = min((size_t)pcmLen, available);
    if (firstChunk > 0) {
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0, hdr + dataOffset, firstChunk,
                                  &written, pdMS_TO_TICKS(250));
        if (err != ESP_OK) {
            Serial.printf("[PLAY] Initial I2S write error: %d\n", (int)err);
            return false;
        }
        wav.dataRemaining -= written;
    }
    return true;
}

static void wavWrite(const uint8_t* data, size_t len) {
    if (!wav.active || wav.dataRemaining == 0 || !i2sOutputInstalled) return;

    size_t toWrite = min(len, (size_t)wav.dataRemaining);
    size_t writtenTotal = 0;

    while (writtenTotal < toWrite) {
        size_t chunk = min((size_t)1024, toWrite - writtenTotal);
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0, data + writtenTotal, chunk,
                                  &written, pdMS_TO_TICKS(250));
        if (err != ESP_OK || written == 0) {
            Serial.printf("[PLAY] I2S write stopped: err=%d written=%u\n",
                          (int)err, (unsigned)written);
            break;
        }
        writtenTotal += written;
        delay(0);
    }

    wav.dataRemaining -= writtenTotal;
}

static void wavEnd() {
    if (!wav.active) return;
    if (wav.dataRemaining > 0) {
        Serial.printf("[PLAY] WAV ended early, %lu bytes missing\n",
                      (unsigned long)wav.dataRemaining);
    }
    wav.active = false;
    wav.headerParsed = false;
    wav.headerLen = 0;
    wav.dataRemaining = 0;
    stopI2SOutput();
    setupI2SOutput(44100, 16, 2);

    lastPlaybackEnd = millis();
    updateDisplay("Playback done");
}

// ==================== PCM RAW STREAMING ====================
static bool pcmRawBegin(uint32_t rate, uint16_t bits, uint16_t ch) {
    if (rate < 8000 || rate > 48000 || bits != 16 || (ch != 1 && ch != 2)) {
        Serial.printf("[PCM] Unsupported: rate=%lu bits=%u ch=%u\n",
                      (unsigned long)rate, bits, ch);
        return false;
    }
    if (!setupI2SOutput(rate, bits, ch)) return false;
    pcmRaw.active = true;
    pcmRaw.sampleRate = rate;
    pcmRaw.bits = bits;
    pcmRaw.channels = ch;
    Serial.printf("[PCM] Stream started: %lu Hz, %u ch, %u bit\n",
                  (unsigned long)rate, ch, bits);
    return true;
}

static void pcmRawWrite(const uint8_t* data, size_t len) {
    if (!pcmRaw.active || !i2sOutputInstalled || len == 0) return;
    size_t writtenTotal = 0;
    while (writtenTotal < len) {
        size_t chunk = min((size_t)1024, len - writtenTotal);
        size_t written = 0;
        esp_err_t err = i2s_write(I2S_NUM_0, data + writtenTotal, chunk,
                                  &written, pdMS_TO_TICKS(250));
        if (err != ESP_OK || written == 0) {
            Serial.printf("[PCM] I2S write stopped: err=%d written=%u\n",
                          (int)err, (unsigned)written);
            break;
        }
        writtenTotal += written;
        delay(0);
    }
}

static void pcmRawEnd() {
    if (!pcmRaw.active) return;
    pcmRaw.active = false;
    stopI2SOutput();
    setupI2SOutput(44100, 16, 2);
    lastPlaybackEnd = millis();
    updateDisplay("Playback done");
}

// ==================== WEBSOCKET ====================
void onWsMessage(uint8_t* payload, size_t length) {
    if (length == 0) return;

    if (pcmRaw.active) {
        pcmRawWrite(payload, length);
        return;
    }

    if (!wav.active) return;

    if (wav.headerParsed) {
        wavWrite(payload, length);
        return;
    }

    size_t room = WAV_HEADER_MAX - wav.headerLen;
    size_t copied = min(length, room);
    if (copied > 0) {
        memcpy(wav.header + wav.headerLen, payload, copied);
        wav.headerLen += copied;
    }

    if (wav.headerLen >= 44) {
        if (!wavBegin(wav.header, wav.headerLen)) {
            Serial.println("[PLAY] WAV header parse failed");
            wav.active = false;
            stopI2SOutput();
            return;
        }
        if (length > copied) {
            wavWrite(payload + copied, length - copied);
        }
    } else if (copied < length || wav.headerLen >= WAV_HEADER_MAX) {
        Serial.println("[PLAY] WAV header is too large or incomplete");
        wav.active = false;
    }
}

void onWsText(const char* text, size_t len) {
    handleJsonMessage(text, len);
}

void onWsEvent(WStype_t type, uint8_t* payload, size_t length) {
    switch (type) {
        case WStype_CONNECTED:
            wsConnected = true;
            Serial.println("[WS] Connected");
            updateDisplay("WS connected");
            break;
        case WStype_DISCONNECTED:
            wsConnected = false;
            Serial.printf("[WS] Disconnected code=%u\n", (unsigned)length);
            updateDisplay("WS disconnected");
            break;
        case WStype_TEXT:
            onWsText((const char*)payload, length);
            break;
        case WStype_BIN:
            onWsMessage(payload, length);
            break;
        default:
            break;
    }
}

// ==================== BLE ====================
class WifiWriteCallback : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pChar, NimBLEConnInfo& connInfo) override {
        std::string val = pChar->getValue();
        if (val.empty()) return;

        JsonDocument doc;
        if (deserializeJson(doc, val.c_str())) return;
        const char* ssid = doc["ssid"] | "";
        const char* pass = doc["password"] | "";
        if (strlen(ssid) == 0) return;

        pendingSsid = ssid;
        pendingPass = pass;
        wifiCredsReady = true;
        Serial.printf("[BLE] SSID received: %s\n", ssid);
        updateDisplay("WiFi received");
    }
};

class ServerCB : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* s, NimBLEConnInfo& connInfo) override {
        bleConnected = true;
        updateDisplay("BLE connected");
    }
    void onDisconnect(NimBLEServer* s, NimBLEConnInfo& connInfo, int reason) override {
        bleConnected = false;
        s->startAdvertising();
        updateDisplay("BLE advertising");
    }
};

void setupBLE() {
    NimBLEDevice::init("Charlie-Assistant");
    pServer = NimBLEDevice::createServer();
    pServer->setCallbacks(new ServerCB());
    NimBLEService* svc = pServer->createService("12345678-1234-1234-1234-123456789abc");

    pWifiChar = svc->createCharacteristic(
        "87654321-4321-4321-4321-cba987654321",
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    pWifiChar->setCallbacks(new WifiWriteCallback());

    pStatusChar = svc->createCharacteristic(
        "11111111-2222-3333-4444-555555555555",
        NIMBLE_PROPERTY::NOTIFY
    );

    svc->start();
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->addServiceUUID(svc->getUUID());
    adv->enableScanResponse(true);
    adv->setName("Charlie-Assistant");
    adv->start();
    Serial.println("[BLE] Advertising started");
    updateDisplay("BLE advertising");
}

void killBLE() {
    if (bleKilled) return;
    Serial.println("[BLE] Deinitializing (killBLE)...");
    NimBLEDevice::deinit(true);
    bleKilled = true;
    bleConnected = false;
    pServer = nullptr;
    pWifiChar = nullptr;
    pStatusChar = nullptr;
    Serial.println("[BLE] Deinitialized. RAM freed.");
}

// ==================== WIFI STATE MACHINE ====================
void wifiTick() {
    if (wifiCredsReady && wifiState == WIFI_IDLE) {
        wifiCredsReady = false;
        wifiSsid = pendingSsid;
        wifiPassword = pendingPass;
        Serial.printf("[WiFi] Connecting to %s...\n", wifiSsid.c_str());

        killBLE();

        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        delay(100);

        WiFi.mode(WIFI_STA);
        WiFi.setHostname("Charlie-Assistant");
        WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
        wifiState = WIFI_CONNECTING;
        wifiStateStart = millis();
        updateDisplay("WiFi connecting...");
        return;
    }

    switch (wifiState) {
        case WIFI_CONNECTING: {
            if (WiFi.status() == WL_CONNECTED) {
                wifiConnected = true;
                Serial.printf("[WiFi] IP: %s\n", WiFi.localIP().toString().c_str());
                updateDisplay("WiFi OK");

                configTime(TZ_OFFSET_SEC, 0, "pool.ntp.org", "time.nist.gov");
                ntpTries = 0;
                wifiState = WIFI_NTP;
                wifiStateStart = millis();
            } else if (millis() - wifiStateStart > 60000) {
                Serial.println("[WiFi] Failed (timeout)");
                updateDisplay("WiFi failed");
                wifiState = WIFI_FAILED;
            }
            break;
        }
        case WIFI_NTP: {
            time_t now = time(nullptr);
            if (now >= 100000) {
                struct tm t;
                localtime_r(&now, &t);
                Serial.printf("[NTP] Time synced: %02d:%02d:%02d (local)\n",
                              t.tm_hour, t.tm_min, t.tm_sec);
                wifiState = WIFI_WS_START;
            } else if (++ntpTries > 40) {
                Serial.println("[NTP] Timeout, continuing anyway");
                wifiState = WIFI_WS_START;
            } else {
                delay(250);
            }
            break;
        }
        case WIFI_WS_START: {
            // БЫЛО: wsClient.begin(WS_HOST, WS_PORT, WS_PATH);
            wsClient.beginSSL(WS_HOST, WS_PORT, WS_PATH);
            wsClient.onEvent(onWsEvent);
            wsClient.setReconnectInterval(3000);
            wsClient.enableHeartbeat(30000, 10000, 3);
            wsStarted = true;
            wifiState = WIFI_IDLE;
            Serial.println("[WS] beginSSL() called");
            break;
        }
        default:
            break;
    }
}

// ==================== LOUD SOUND DETECTOR ====================
static unsigned long loudSince = 0;
static bool loudActive = false;

static bool pollLoudSound() {
    size_t br = 0;
    if (i2s_read(I2S_NUM_1, wake_raw, sizeof(wake_raw), &br, 0) != ESP_OK) return false;
    size_t n = br / (sizeof(int32_t) * 2);
    if (n == 0) return false;

    uint64_t sumSq = 0;
    for (size_t i = 0; i < n; i++) {
        int16_t l = (int16_t)((uint32_t)wake_raw[i * 2] >> 16);
        sumSq += (int32_t)l * l;
    }
    uint32_t rms = (uint32_t)sqrt((double)sumSq / n);

    if (rms > WAKE_RMS_THRESHOLD) {
        if (!loudActive) { loudActive = true; loudSince = millis(); }
        if (millis() - loudSince >= WAKE_CONFIRM_MS) {
            Serial.printf("[WAKE] Loud sound rms=%u (L)\n", rms);
            loudActive = false;
            return true;
        }
    } else {
        loudActive = false;
    }
    return false;
}

// ==================== RECORD & SEND ====================
void recordAndSend() {
    if (!wsConnected) { updateDisplay("WS not connected"); return; }

    recording = true;
    updateDisplay("Recording...");
    wsClient.sendTXT("{\"type\":\"audio_start\"}");

    size_t sent = 0;
    const size_t total = (size_t)SAMPLE_RATE * RECORD_SECONDS;
    int timeouts = 0;

    while (sent < total) {
        size_t br = 0;
        esp_err_t r = i2s_read(I2S_NUM_1, rec_raw, sizeof(rec_raw), &br, pdMS_TO_TICKS(500));
        if (r != ESP_OK || br == 0) {
            if (++timeouts > 3) break;
            continue;
        }
        timeouts = 0;
        size_t n = br / (sizeof(int32_t) * 2);
        if (n == 0) continue;
        for (size_t i = 0; i < n; i++) {
            rec_pcm[i] = (int16_t)((uint32_t)rec_raw[i * 2] >> 16);
        }
        wsClient.sendBIN((uint8_t*)rec_pcm, n * sizeof(int16_t));
        sent += n;
        wsClient.loop();
        delay(0);
    }
    wsClient.sendTXT("{\"type\":\"audio_end\"}");
    recording = false;
    updateDisplay("Sent");
}

// ==================== JSON HANDLER ====================
void handleJsonMessage(const char* text, size_t len) {
    JsonDocument d;
    DeserializationError err = deserializeJson(d, text, len);
    if (err) {
        Serial.printf("[WS] Invalid JSON: %s\n", err.c_str());
        return;
    }

    const char* t = d["type"] | "";

    if (strcmp(t, "emotion") == 0) {
        const char* emo = d["emotion"] | "neutral";
        emotionName = emo;
        emotionAt = millis();
        emotionActive = (emotionName != "neutral");
        Serial.printf("[EMO] %s\n", emotionName.c_str());
        if (!recording) updateDisplay("Ready (listening)");
        return;
    }

    if (strcmp(t, "answer") == 0) {
        updateDisplay("Answering...");
        return;
    }
    if (strcmp(t, "transcript") == 0) {
        updateDisplay("Heard you");
        return;
    }

    if (strcmp(t, "status") == 0 || strcmp(t, "error") == 0) {
        const char* msg = d["msg"] | "";
        updateDisplay(msg);
    } else if (strcmp(t, "start") == 0) {
        const char* kind = d["kind"] | "";
        if (strcmp(kind, "audio") == 0) {
            if (pcmRaw.active) pcmRawEnd();
            if (!wav.active) {
                wav.active = true;
                wav.headerParsed = false;
                wav.headerLen = 0;
                wav.dataRemaining = 0;
                wav.sampleRate = 44100;
                wav.channels = 2;
                wav.bits = 16;
                updateDisplay("Playing answer...");
            }
        } else if (strcmp(kind, "pcm_raw") == 0) {
            if (wav.active) wavEnd();
            updateDisplay("Playing music...");
            if (!pcmRawBegin(16000, 16, 1)) {
                Serial.println("[PCM] Failed to start raw PCM stream");
                pcmRaw.active = false;
                stopI2SOutput();
                setupI2SOutput(44100, 16, 2);
            }
        }
    } else if (strcmp(t, "end") == 0) {
        if (pcmRaw.active) {
            pcmRawEnd();
        } else if (wav.active) {
            wavEnd();
        }
    }
}

// ==================== SETUP ====================
void setup() {
    Serial.begin(115200);
    Serial.println("\n=== Charlie Voice Assistant (LEFT channel + PCM raw + EMOJI) ===");

    setupMicLRSelect();

    Wire.begin(MY_SDA, MY_SCL);
    if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
        display.clearDisplay();
        display.display();
    }

    updateDisplay("Booting...");
    setupI2SOutput(44100, 16, 2);
    setupI2SMic();
    micDiagnostics();
    setupBLE();

    Serial.println("[MAIN] Ready. Waiting BLE credentials...");
}

// ==================== LOOP ====================
void loop() {
    wifiTick();
    if (wsStarted) wsClient.loop();

    static unsigned long lastClock = 0;
    if (millis() - lastClock >= 1000) {
        lastClock = millis();
        if (!recording && !wav.active && !pcmRaw.active) updateDisplay("Ready (listening)");
    }

    if (emotionActive) {
        static unsigned long lastEmoDraw = 0;
        if (millis() - lastEmoDraw >= EMOTION_BLINK_MS) {
            lastEmoDraw = millis();
            if (!recording) updateDisplay("Ready (listening)");
        }
        if (millis() - emotionAt > EMOTION_HOLD_MS) {
            emotionActive = false;
            if (!recording && !wav.active && !pcmRaw.active) {
                updateDisplay("Ready (listening)");
            }
        }
    }

    bool cooldownPassed = (millis() - lastPlaybackEnd > WAKE_COOLDOWN_MS);

    if (!recording && !wav.active && !pcmRaw.active && wsConnected && cooldownPassed) {
        if (pollLoudSound()) recordAndSend();
    }

    delay(5);
}
