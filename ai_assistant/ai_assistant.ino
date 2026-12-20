#include <driver/gpio.h>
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
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/ringbuf.h>
#include <freertos/semphr.h>

// ==================== RGB LED ====================
#define RGB_PIN        48
#define RGB_BRIGHTNESS 40

// ==================== ESP-SR ====================
#include "esp_afe_sr_iface.h"
#include "esp_afe_sr_models.h"
#include "esp_afe_config.h"
#include "model_path.h"

// ==================== PIN CONFIG ====================
#define AMP_SD        47
#define I2S_BCLK_OUT  45
#define I2S_LRC_OUT   9
#define I2S_DIN_OUT   40

#define I2S_SCK_IN    11
#define I2S_WS_IN     15
#define I2S_SD_IN     13

#define MIC_LR_SELECT 4

#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_RESET    -1
#define MY_SDA 17
#define MY_SCL 18
#define OLED_ADDRESS 0x3C

#define OLED_PWR_PIN  21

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

// ==================== WAKE-WORD ====================
#define WAKE_COOLDOWN_MS     1500

// ==================== EMOTION ====================
#define EMOTION_HOLD_MS      6000
#define EMOTION_BLINK_MS     400

// ==================== AUDIO BUFFER SIZES ====================
#define AUDIO_RING_SIZE       (64 * 1024)

// ==================== VOLUME ====================
#define VOLUME_DEFAULT        128
#define VOLUME_MAX            256

// ==================== FADE ====================
#define FADE_SAMPLES          320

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

static int32_t* rec_raw = nullptr;
static int16_t* rec_pcm = nullptr;

// ==================== RGB STATE (базовые функции) ====================
struct RgbState {
    uint8_t r = 0, g = 0, b = 0;
    unsigned long lastUpdate = 0;
    unsigned long phaseStart = 0;
    int mode = 0;
};
static RgbState rgb;

static void rgbSet(uint8_t r, uint8_t g, uint8_t b) {
    rgb.r = r; rgb.g = g; rgb.b = b;
    neopixelWrite(RGB_PIN, r, g, b);
}

static void rgbBreathe(uint8_t r, uint8_t g, uint8_t b, unsigned long periodMs) {
    unsigned long now = millis();
    float phase = (float)(now % periodMs) / (float)periodMs;
    float k = 0.5f - 0.5f * cosf(phase * 2.0f * PI);
    uint8_t rr = (uint8_t)((float)r * k * RGB_BRIGHTNESS / 255.0f);
    uint8_t gg = (uint8_t)((float)g * k * RGB_BRIGHTNESS / 255.0f);
    uint8_t bb = (uint8_t)((float)b * k * RGB_BRIGHTNESS / 255.0f);
    rgbSet(rr, gg, bb);
}

static void rgbPulse(uint8_t r, uint8_t g, uint8_t b, unsigned long periodMs) {
    unsigned long now = millis();
    bool on = ((now % periodMs) < (periodMs / 2));
    if (on) {
        rgbSet((uint8_t)(r * RGB_BRIGHTNESS / 255),
               (uint8_t)(g * RGB_BRIGHTNESS / 255),
               (uint8_t)(b * RGB_BRIGHTNESS / 255));
    } else {
        rgbSet(0, 0, 0);
    }
}

static void rgbRainbow(unsigned long periodMs) {
    unsigned long now = millis();
    float h = (float)(now % periodMs) / (float)periodMs * 360.0f;
    float c = 1.0f;
    float x = c * (1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f));
    float m = 0.0f;
    float r1=0, g1=0, b1=0;
    if (h < 60)      { r1=c; g1=x; b1=0; }
    else if (h < 120){ r1=x; g1=c; b1=0; }
    else if (h < 180){ r1=0; g1=c; b1=x; }
    else if (h < 240){ r1=0; g1=x; b1=c; }
    else if (h < 300){ r1=x; g1=0; b1=c; }
    else             { r1=c; g1=0; b1=x; }
    rgbSet((uint8_t)((r1 + m) * RGB_BRIGHTNESS),
           (uint8_t)((g1 + m) * RGB_BRIGHTNESS),
           (uint8_t)((b1 + m) * RGB_BRIGHTNESS));
}

// ==================== ESP-SR STATE ====================
static const esp_afe_sr_iface_t *afe_handle = nullptr;
static esp_afe_sr_data_t *afe_data = nullptr;
static int afe_feed_chunksize = 0;
static int afe_feed_nch = 0;
static unsigned long lastWakeWordTime = 0;

// ==================== EMOTION STATE ====================
static String   emotionName = "neutral";
static unsigned long emotionAt = 0;
static bool     emotionActive = false;
static bool     emotionDirty = false;

// ==================== AUDIO OUTPUT STATE ====================
enum AudioMode {
    AUDIO_IDLE = 0,
    AUDIO_WAV,
    AUDIO_PCM_RAW
};

struct AudioOut {
    AudioMode mode = AUDIO_IDLE;
    uint32_t sampleRate = 44100;
    uint16_t channels = 2;
    uint16_t bits = 16;

    uint8_t  wavHeader[WAV_HEADER_MAX];
    size_t   wavHeaderLen = 0;
    bool     wavHeaderParsed = false;
    uint32_t wavDataRemaining = 0;

    RingbufHandle_t ring = nullptr;

    bool i2sInstalled = false;
    uint32_t i2sRate = 0;
    uint16_t i2sCh = 0;
    uint16_t i2sBits = 0;

    TaskHandle_t task = nullptr;
    SemaphoreHandle_t lock = nullptr;
    volatile bool stopRequested = false;
    volatile bool drainDone = false;

    volatile uint16_t volume = VOLUME_DEFAULT;

    volatile bool fadeInPending = false;
    volatile bool fadeOutPending = false;
    volatile uint32_t fadeSamplesLeft = 0;
    volatile bool fadeActive = false;
    volatile bool fadeIsOut = false;

    float dcX1[2] = {0, 0};
    float dcY1[2] = {0, 0};
    float hpX1[2] = {0, 0};
    float hpY1[2] = {0, 0};
};

static AudioOut audio;

static unsigned long lastPlaybackEnd = 0;

void handleJsonMessage(const char* text, size_t len);

// ==================== RGB TICK (после всех объявлений) ====================
static void rgbTick() {
    if (recording) {
        rgbPulse(255, 0, 0, 400);
        return;
    }
    if (audio.mode != AUDIO_IDLE) {
        rgbRainbow(3000);
        return;
    }
    if (emotionActive) {
        if (emotionName == "music")      rgbRainbow(2000);
        else if (emotionName == "joy")   rgbPulse(0, 255, 0, 500);
        else if (emotionName == "heart" || emotionName == "love") rgbBreathe(255, 0, 128, 2000);
        else if (emotionName == "sad")   rgbBreathe(0, 0, 255, 3000);
        else if (emotionName == "angry") rgbPulse(255, 0, 0, 300);
        else if (emotionName == "think") rgbBreathe(255, 255, 0, 2500);
        else                             rgbBreathe(255, 255, 255, 3000);
        return;
    }
    if (wsConnected) {
        rgbBreathe(0, 255, 0, 3000);
        return;
    }
    if (wifiConnected) {
        rgbBreathe(0, 128, 255, 2500);
        return;
    }
    if (!bleKilled) {
        rgbBreathe(0, 0, 255, 2000);
        return;
    }
    rgbBreathe(255, 128, 0, 3000);
}

// ==================== TIME ====================
static const long TZ_OFFSET_SEC = 10800;

// ==================== WIFI STATE MACHINE ====================
enum WifiState { WIFI_IDLE, WIFI_CONNECTING, WIFI_NTP, WIFI_WS_START, WIFI_FAILED };
static volatile WifiState wifiState = WIFI_IDLE;
static volatile bool wifiCredsReady = false;
static String pendingSsid, pendingPass;
static unsigned long wifiStateStart = 0;
static int ntpTries = 0;

// ==================== PSRAM HELPERS ====================
static void* psram_alloc(size_t size) {
    void* p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        Serial.printf("[PSRAM] alloc %u failed, fallback to SRAM\n", (unsigned)size);
        p = malloc(size);
    }
    return p;
}

static void* psram_calloc(size_t n, size_t size) {
    void* p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) {
        Serial.printf("[PSRAM] calloc %u failed, fallback to SRAM\n", (unsigned)(n * size));
        p = calloc(n, size);
    }
    return p;
}

static void psram_stats() {
    Serial.printf("[PSRAM] found=%d total=%u free=%u | SRAM free=%u\n",
                  (int)psramFound(),
                  (unsigned)ESP.getPsramSize(),
                  (unsigned)ESP.getFreePsram(),
                  (unsigned)ESP.getFreeHeap());
}

// ==================== MIC L/R SELECT ====================
static inline void setupMicLRSelect() {
    pinMode(MIC_LR_SELECT, OUTPUT);
    digitalWrite(MIC_LR_SELECT, LOW);
}

// ==================== I2S OUTPUT ====================
static bool ensureI2SOutput(uint32_t rate, uint16_t bits, uint16_t ch) {
    if (audio.i2sInstalled &&
        audio.i2sRate == rate &&
        audio.i2sBits == bits &&
        audio.i2sCh == ch) {
        return true;
    }

    if (audio.i2sInstalled) {
        i2s_stop(I2S_NUM_0);
        i2s_driver_uninstall(I2S_NUM_0);
        audio.i2sInstalled = false;
    }

    i2s_config_t cfg = {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = rate,
        .bits_per_sample = (i2s_bits_per_sample_t)bits,
        .channel_format = (ch == 1) ? I2S_CHANNEL_FMT_ONLY_LEFT
                                    : I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = 12,
        .dma_buf_len = 1024,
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
    err = i2s_set_pin(I2S_NUM_0, &pins);
    if (err != ESP_OK) {
        Serial.printf("[I2S OUT] set_pin failed: %d\n", (int)err);
        i2s_driver_uninstall(I2S_NUM_0);
        return false;
    }

    i2s_zero_dma_buffer(I2S_NUM_0);
    i2s_start(I2S_NUM_0);
    pinMode(AMP_SD, OUTPUT);
    digitalWrite(AMP_SD, HIGH);

    audio.i2sInstalled = true;
    audio.i2sRate = rate;
    audio.i2sBits = bits;
    audio.i2sCh = ch;
    Serial.printf("[I2S OUT] installed: %lu Hz, %u ch, %u bit\n",
                  (unsigned long)rate, ch, bits);
    return true;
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
    int32_t* buf = (int32_t*)psram_alloc(512 * sizeof(int32_t));
    if (!buf) return;
    uint64_t sqL = 0, sqR = 0;
    size_t n = 0;
    unsigned long t0 = millis();
    while (millis() - t0 < 1000) {
        size_t br = 0;
        if (i2s_read(I2S_NUM_1, buf, 512 * sizeof(int32_t), &br, 100) != ESP_OK) continue;
        size_t frames = br / 8;
        for (size_t i = 0; i < frames; i++) {
            int16_t l = (int16_t)((uint32_t)buf[i * 2]     >> 16);
            int16_t r = (int16_t)((uint32_t)buf[i * 2 + 1] >> 16);
            sqL += (int32_t)l * l;
            sqR += (int32_t)r * r;
            n++;
        }
    }
    free(buf);
    if (n == 0) return;
    Serial.printf("[MIC] L_rms=%u R_rms=%u frames=%u\n",
                  (unsigned)sqrt((double)sqL / n),
                  (unsigned)sqrt((double)sqR / n),
                  (unsigned)n);
}

// ==================== EMOTION DRAW ====================
static void drawEmotionSmall(const String& emo, int cx, int cy) {
    if (emo == "music") {
        display.drawLine(cx - 4, cy - 5, cx - 4, cy + 3, SSD1306_WHITE);
        display.drawLine(cx + 2, cy - 6, cx + 2, cy + 2, SSD1306_WHITE);
        display.drawLine(cx - 4, cy - 5, cx + 2, cy - 6, SSD1306_WHITE);
        display.fillCircle(cx - 6, cy + 4, 2, SSD1306_WHITE);
        display.fillCircle(cx + 0, cy + 3, 2, SSD1306_WHITE);
    } else if (emo == "heart" || emo == "love") {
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
    } else if (emo == "think") {
        display.fillCircle(cx - 5, cy + 2, 1, SSD1306_WHITE);
        display.fillCircle(cx,     cy + 2, 1, SSD1306_WHITE);
        display.fillCircle(cx + 5, cy + 2, 1, SSD1306_WHITE);
    }
}

static void drawEmotion() {
    if (!emotionActive) return;
    unsigned long dt = millis() - emotionAt;
    if (dt > EMOTION_HOLD_MS) {
        emotionActive = false;
        emotionName = "neutral";
        emotionDirty = true;
        return;
    }
    bool blinkOn = true;
    if (emotionName == "music" || emotionName == "joy" || emotionName == "heart") {
        blinkOn = ((dt / EMOTION_BLINK_MS) % 2) == 0;
        if (!blinkOn) return;
    }
    int cx = SCREEN_WIDTH - 14;
    int cy = SCREEN_HEIGHT - 8;
    drawEmotionSmall(emotionName, cx, cy);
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
    snprintf(buf, sizeof(buf), "WiFi:%s WS:%s",
             wifiConnected ? "OK" : "--", wsConnected ? "OK" : "--");
    display.setCursor(0, 47); display.println(buf);
    snprintf(buf, sizeof(buf), "BLE:%s",
             bleKilled ? "OFF" : (bleConnected ? "CONN" : "ADV"));
    display.setCursor(0, 55); display.println(buf);
}

void updateDisplay(const char* l1) {
    display.clearDisplay();
    drawBigTime();
    drawStatusLine(l1);
    drawEmotion();
    display.display();
}

// ==================== WAV PARSER ====================
static uint16_t readLE16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}
static uint32_t readLE32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool parseWavHeader(const uint8_t* hdr, size_t hdrLen, size_t* dataOffset) {
    if (hdrLen < 12 || memcmp(hdr, "RIFF", 4) != 0 ||
        memcmp(hdr + 8, "WAVE", 4) != 0) return false;

    size_t off = 12;
    bool fmtFound = false;
    size_t dataOff = 0;
    uint32_t pcmLen = 0;
    uint16_t audioFormat = 0;
    uint16_t ch = 0, bits = 0;
    uint32_t rate = 0;

    while (off + 8 <= hdrLen) {
        const uint8_t* id = hdr + off;
        uint32_t chunkSize = readLE32(hdr + off + 4);
        size_t body = off + 8;

        if (memcmp(id, "fmt ", 4) == 0) {
            if (chunkSize < 16 || body + 16 > hdrLen) return false;
            audioFormat = readLE16(hdr + body);
            ch     = readLE16(hdr + body + 2);
            rate   = readLE32(hdr + body + 4);
            bits   = readLE16(hdr + body + 14);
            fmtFound = true;
        } else if (memcmp(id, "data", 4) == 0) {
            dataOff = body;
            pcmLen = chunkSize;
            break;
        }

        size_t next = body + (size_t)chunkSize + (chunkSize & 1U);
        if (next <= off || next > hdrLen) return false;
        off = next;
    }

    if (!fmtFound || dataOff == 0 || dataOff > hdrLen ||
        audioFormat != 1 || (ch != 1 && ch != 2) ||
        bits != 16 || rate < 8000 || rate > 48000) {
        Serial.printf("[WAV] Unsupported: fmt=%u rate=%lu ch=%u bits=%u\n",
                      audioFormat, (unsigned long)rate, ch, bits);
        return false;
    }

    audio.sampleRate = rate;
    audio.channels = ch;
    audio.bits = bits;
    audio.wavDataRemaining = pcmLen;
    *dataOffset = dataOff;

    Serial.printf("[WAV] %lu Hz, %u ch, %u bit, %lu bytes\n",
                  (unsigned long)rate, ch, bits, (unsigned long)pcmLen);
    return true;
}

// ==================== DSP ====================
static void processAudioBuffer(int16_t* samples, size_t nSamples, uint16_t channels) {
    if (nSamples == 0) return;

    const float dcA = 0.995f;
    const float hpA = 0.98f;
    const float atten = (float)audio.volume / 256.0f;

    bool fade = audio.fadeActive;
    bool fadeOut = audio.fadeIsOut;
    uint32_t fadeTotal = audio.fadeSamplesLeft;
    uint32_t fadePos = 0;

    for (size_t i = 0; i < nSamples; i++) {
        uint16_t ch = (channels == 1) ? 0 : (i % channels);
        float x = (float)samples[i];

        float dcY = x - audio.dcX1[ch] + dcA * audio.dcY1[ch];
        audio.dcX1[ch] = x;
        audio.dcY1[ch] = dcY;

        float hpY = hpA * (audio.hpY1[ch] + dcY - audio.hpX1[ch]);
        audio.hpX1[ch] = dcY;
        audio.hpY1[ch] = hpY;

        float y = hpY * atten;

        if (fade) {
            float g;
            if (fadeOut) g = 1.0f - (float)fadePos / (float)fadeTotal;
            else         g = (float)fadePos / (float)fadeTotal;
            y *= g;
            fadePos++;
            if (fadePos >= fadeTotal) {
                fade = false;
                audio.fadeActive = false;
            }
        }

        const float limit = 32767.0f;
        if (y > limit) y = limit;
        else if (y < -limit) y = -limit;
        else {
            float ay = fabsf(y);
            if (ay > 0.7f * limit) {
                float sign = (y >= 0) ? 1.0f : -1.0f;
                float t = (ay - 0.7f * limit) / (0.3f * limit);
                float compressed = 0.7f * limit + (0.3f * limit) * (t - t * t / 3.0f);
                y = sign * compressed;
            }
        }

        samples[i] = (int16_t)y;
    }

    if (fade) {
        audio.fadeSamplesLeft = fadeTotal - fadePos;
    }
}

// ==================== AUDIO OUTPUT TASK ====================
static void audioOutTask(void* arg) {
    (void)arg;
    const size_t CHUNK_BYTES = 1024;
    uint8_t* chunk = (uint8_t*)psram_alloc(CHUNK_BYTES);
    if (!chunk) {
        Serial.println("[AUDIO] task buffer alloc failed");
        vTaskDelete(NULL);
        return;
    }

    while (true) {
        size_t itemSize = 0;
        uint8_t* item = (uint8_t*)xRingbufferReceiveUpTo(
            audio.ring, &itemSize, pdMS_TO_TICKS(50), CHUNK_BYTES);

        if (item && itemSize > 0) {
            size_t nSamples = itemSize / 2;
            processAudioBuffer((int16_t*)item, nSamples, audio.channels);

            size_t off = 0;
            while (off < itemSize) {
                size_t w = 0;
                esp_err_t err = i2s_write(I2S_NUM_0, item + off,
                                          itemSize - off, &w,
                                          pdMS_TO_TICKS(100));
                if (err != ESP_OK || w == 0) {
                    Serial.printf("[AUDIO] i2s_write err=%d w=%u\n",
                                  (int)err, (unsigned)w);
                    break;
                }
                off += w;
            }
            vRingbufferReturnItem(audio.ring, item);
        }

        if (audio.stopRequested) {
            size_t freeSize = xRingbufferGetCurFreeSize(audio.ring);
            if (freeSize >= AUDIO_RING_SIZE - 8) {
                audio.drainDone = true;
                audio.stopRequested = false;
            }
        }

        vTaskDelay(1);
    }
    free(chunk);
    vTaskDelete(NULL);
}

// ==================== AUDIO CONTROL ====================
static void audioStartWav() {
    if (xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50)) != pdTRUE) return;

    if (audio.mode == AUDIO_PCM_RAW) {
        audio.stopRequested = true;
        audio.drainDone = false;
        xSemaphoreGive(audio.lock);
        unsigned long t0 = millis();
        while (!audio.drainDone && millis() - t0 < 500) delay(5);
        xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50));
    }

    size_t sz = 0;
    void* item;
    while ((item = xRingbufferReceive(audio.ring, &sz, 0)) != NULL) {
        vRingbufferReturnItem(audio.ring, item);
    }

    audio.mode = AUDIO_WAV;
    audio.wavHeaderLen = 0;
    audio.wavHeaderParsed = false;
    audio.wavDataRemaining = 0;
    audio.stopRequested = false;
    audio.drainDone = false;

    memset(audio.dcX1, 0, sizeof(audio.dcX1));
    memset(audio.dcY1, 0, sizeof(audio.dcY1));
    memset(audio.hpX1, 0, sizeof(audio.hpX1));
    memset(audio.hpY1, 0, sizeof(audio.hpY1));
    audio.fadeActive = true;
    audio.fadeIsOut = false;
    audio.fadeSamplesLeft = FADE_SAMPLES;

    xSemaphoreGive(audio.lock);
    updateDisplay("Playing answer...");
}

static void audioStartPcmRaw(uint32_t rate, uint16_t bits, uint16_t ch) {
    if (xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50)) != pdTRUE) return;

    if (audio.mode == AUDIO_WAV) {
        audio.stopRequested = true;
        audio.drainDone = false;
        xSemaphoreGive(audio.lock);
        unsigned long t0 = millis();
        while (!audio.drainDone && millis() - t0 < 500) delay(5);
        xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50));
    }

    size_t sz = 0;
    void* item;
    while ((item = xRingbufferReceive(audio.ring, &sz, 0)) != NULL) {
        vRingbufferReturnItem(audio.ring, item);
    }

    if (!ensureI2SOutput(rate, bits, ch)) {
        Serial.println("[AUDIO] ensureI2SOutput failed for PCM");
        audio.mode = AUDIO_IDLE;
        xSemaphoreGive(audio.lock);
        return;
    }

    audio.mode = AUDIO_PCM_RAW;
    audio.sampleRate = rate;
    audio.channels = ch;
    audio.bits = bits;
    audio.stopRequested = false;
    audio.drainDone = false;

    memset(audio.dcX1, 0, sizeof(audio.dcX1));
    memset(audio.dcY1, 0, sizeof(audio.dcY1));
    memset(audio.hpX1, 0, sizeof(audio.hpX1));
    memset(audio.hpY1, 0, sizeof(audio.hpY1));
    audio.fadeActive = true;
    audio.fadeIsOut = false;
    audio.fadeSamplesLeft = FADE_SAMPLES;

    xSemaphoreGive(audio.lock);
    updateDisplay("Playing music...");
}

static void audioEnd() {
    if (xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50)) != pdTRUE) return;
    if (audio.mode == AUDIO_IDLE) {
        xSemaphoreGive(audio.lock);
        return;
    }

    audio.fadeActive = true;
    audio.fadeIsOut = true;
    audio.fadeSamplesLeft = FADE_SAMPLES;

    audio.stopRequested = true;
    audio.drainDone = false;
    xSemaphoreGive(audio.lock);

    unsigned long t0 = millis();
    while (!audio.drainDone && millis() - t0 < 1000) {
        delay(5);
    }

    if (xSemaphoreTake(audio.lock, pdMS_TO_TICKS(50)) != pdTRUE) return;
    audio.mode = AUDIO_IDLE;
    audio.wavHeaderParsed = false;
    audio.wavHeaderLen = 0;
    audio.wavDataRemaining = 0;
    audio.stopRequested = false;
    audio.drainDone = false;
    audio.fadeActive = false;
    xSemaphoreGive(audio.lock);

    lastPlaybackEnd = millis();
    updateDisplay("Playback done");
}

// ==================== WS AUDIO HANDLER ====================
void onWsBinary(uint8_t* payload, size_t length) {
    if (length == 0) return;

    if (audio.mode == AUDIO_PCM_RAW) {
        if (xRingbufferSend(audio.ring, payload, length, 0) != pdTRUE) {
            Serial.printf("[AUDIO] ring full, dropped %u bytes (PCM)\n", (unsigned)length);
        }
        return;
    }

    if (audio.mode != AUDIO_WAV) return;

    if (!audio.wavHeaderParsed) {
        size_t room = WAV_HEADER_MAX - audio.wavHeaderLen;
        size_t copied = min(length, room);
        if (copied > 0) {
            memcpy(audio.wavHeader + audio.wavHeaderLen, payload, copied);
            audio.wavHeaderLen += copied;
        }

        if (audio.wavHeaderLen >= 44) {
            size_t dataOff = 0;
            if (!parseWavHeader(audio.wavHeader, audio.wavHeaderLen, &dataOff)) {
                Serial.println("[WAV] header parse failed");
                audio.mode = AUDIO_IDLE;
                return;
            }
            if (!ensureI2SOutput(audio.sampleRate, audio.bits, audio.channels)) {
                Serial.println("[WAV] ensureI2SOutput failed");
                audio.mode = AUDIO_IDLE;
                return;
            }
            audio.wavHeaderParsed = true;

            size_t avail = audio.wavHeaderLen - dataOff;
            size_t firstChunk = min(avail, (size_t)audio.wavDataRemaining);
            if (firstChunk > 0) {
                if (xRingbufferSend(audio.ring, audio.wavHeader + dataOff,
                                    firstChunk, pdMS_TO_TICKS(20)) != pdTRUE) {
                    Serial.println("[WAV] ring full on header tail");
                } else {
                    audio.wavDataRemaining -= firstChunk;
                }
            }

            if (length > copied) {
                size_t rem = length - copied;
                size_t toSend = min(rem, (size_t)audio.wavDataRemaining);
                if (toSend > 0) {
                    if (xRingbufferSend(audio.ring, payload + copied,
                                        toSend, pdMS_TO_TICKS(20)) != pdTRUE) {
                        Serial.printf("[WAV] ring full, dropped %u bytes\n", (unsigned)toSend);
                    } else {
                        audio.wavDataRemaining -= toSend;
                    }
                }
            }
        } else if (copied < length || audio.wavHeaderLen >= WAV_HEADER_MAX) {
            Serial.println("[WAV] header too large or incomplete");
            audio.mode = AUDIO_IDLE;
        }
        return;
    }

    if (audio.wavDataRemaining == 0) return;
    size_t toSend = min(length, (size_t)audio.wavDataRemaining);
    if (xRingbufferSend(audio.ring, payload, toSend, pdMS_TO_TICKS(20)) != pdTRUE) {
        Serial.printf("[WAV] ring full, dropped %u bytes\n", (unsigned)toSend);
    } else {
        audio.wavDataRemaining -= toSend;
    }
}

// ==================== WEBSOCKET ====================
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
            onWsBinary(payload, length);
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
    Serial.println("[BLE] Deinitializing...");
    NimBLEDevice::deinit(true);
    bleKilled = true;
    bleConnected = false;
    pServer = nullptr;
    pWifiChar = nullptr;
    pStatusChar = nullptr;
    Serial.println("[BLE] Deinitialized.");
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
        WiFi.setSleep(false);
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
                Serial.printf("[NTP] Synced: %02d:%02d:%02d\n",
                              t.tm_hour, t.tm_min, t.tm_sec);
                wifiState = WIFI_WS_START;
            } else if (++ntpTries > 40) {
                Serial.println("[NTP] Timeout, continuing");
                wifiState = WIFI_WS_START;
            } else {
                delay(250);
            }
            break;
        }
        case WIFI_WS_START: {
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
        esp_err_t r = i2s_read(I2S_NUM_1, rec_raw,
                               256 * 2 * sizeof(int32_t), &br,
                               pdMS_TO_TICKS(500));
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
        emotionDirty = true;
        Serial.printf("[EMO] %s\n", emotionName.c_str());
        return;
    }

    if (strcmp(t, "volume") == 0) {
        int v = d["value"] | VOLUME_DEFAULT;
        if (v < 0) v = 0;
        if (v > VOLUME_MAX) v = VOLUME_MAX;
        audio.volume = (uint16_t)v;
        Serial.printf("[VOL] %u/%u\n", audio.volume, VOLUME_MAX);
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
            audioStartWav();
        } else if (strcmp(kind, "pcm_raw") == 0) {
            audioStartPcmRaw(16000, 16, 1);
        }
    } else if (strcmp(t, "end") == 0) {
        audioEnd();
    }
}

// ==================== ESP-SR WAKE-WORD ====================
static bool setupWakeWord_ESP_SR() {
    srmodel_list_t *models = esp_srmodel_init("model");
    if (!models) {
        Serial.println("[WW] esp_srmodel_init failed");
        return false;
    }

    afe_config_t *afe_config = afe_config_init("M", models, AFE_TYPE_SR, AFE_MODE_LOW_COST);
    if (!afe_config) {
        Serial.println("[WW] afe_config_init failed");
        return false;
    }

    afe_config->wakenet_init = true;
    afe_config->vad_init = true;
    afe_config->aec_init = false;

    afe_handle = esp_afe_handle_from_config(afe_config);
    if (!afe_handle) {
        Serial.println("[WW] esp_afe_handle_from_config failed");
        afe_config_free(afe_config);
        return false;
    }

    afe_data = afe_handle->create_from_config(afe_config);
    afe_config_free(afe_config);

    if (!afe_data) {
        Serial.println("[WW] create_from_config failed");
        return false;
    }

    afe_feed_chunksize = afe_handle->get_feed_chunksize(afe_data);
    afe_feed_nch = afe_handle->get_feed_channel_num(afe_data);

    Serial.printf("[WW] ESP-SR ready, chunksize=%d, nch=%d\n",
                  afe_feed_chunksize, afe_feed_nch);
    return true;
}

static bool pollWakeWord_ESP_SR() {
    if (!afe_data || !afe_handle) return false;
    if (millis() - lastWakeWordTime < WAKE_COOLDOWN_MS) return false;

    int16_t *mic_buf = (int16_t *)malloc(afe_feed_chunksize * afe_feed_nch * sizeof(int16_t));
    if (!mic_buf) return false;

    size_t collected = 0;
    while (collected < (size_t)afe_feed_chunksize) {
        size_t br = 0;
        esp_err_t r = i2s_read(I2S_NUM_1, rec_raw,
                               256 * 2 * sizeof(int32_t), &br,
                               pdMS_TO_TICKS(100));
        if (r != ESP_OK || br == 0) {
            free(mic_buf);
            return false;
        }
        size_t n = br / (sizeof(int32_t) * 2);
        for (size_t i = 0; i < n && collected < (size_t)afe_feed_chunksize; i++) {
            mic_buf[collected++] = (int16_t)((uint32_t)rec_raw[i * 2] >> 16);
        }
    }

    afe_handle->feed(afe_data, mic_buf);
    free(mic_buf);

    afe_fetch_result_t *res = afe_handle->fetch(afe_data);
    if (res && res->wakeup_state == WAKENET_DETECTED) {
        Serial.printf("[WW] WakeNet detected, model_index=%d\n",
                      res->wakenet_model_index);
        lastWakeWordTime = millis();
        return true;
    }
    return false;
}

// ==================== SETUP ====================
void setup() {

    Serial.begin(115200);
    Serial.println("\n=== Charlie Voice Assistant (v3, volume+softclip + RGB) ===");

    pinMode(OLED_PWR_PIN, OUTPUT);
    digitalWrite(OLED_PWR_PIN, HIGH);
    gpio_set_drive_capability((gpio_num_t)OLED_PWR_PIN, GPIO_DRIVE_CAP_3);
    delay(100);

    pinMode(RGB_PIN, OUTPUT);
    rgbSet(0, 0, 0);

    psram_stats();

    rec_raw = (int32_t*)psram_alloc(256 * 2 * sizeof(int32_t));
    rec_pcm = (int16_t*)psram_alloc(256 * sizeof(int16_t));

    if (!rec_raw || !rec_pcm) {
        Serial.println("[CRITICAL] alloc failed");
    }

    audio.lock = xSemaphoreCreateMutex();
    audio.ring = xRingbufferCreate(AUDIO_RING_SIZE, RINGBUF_TYPE_BYTEBUF);
    if (!audio.ring) {
        Serial.println("[CRITICAL] ringbuffer create failed");
    }
    audio.volume = VOLUME_DEFAULT;
    xTaskCreatePinnedToCore(audioOutTask, "audioOut", 4096, NULL, 5, &audio.task, 0);

    setupMicLRSelect();

    Wire.begin(MY_SDA, MY_SCL);
    if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS)) {
        display.clearDisplay();
        display.display();
    }

    updateDisplay("Booting...");
    ensureI2SOutput(44100, 16, 2);
    setupI2SMic();
    micDiagnostics();

    if (!setupWakeWord_ESP_SR()) {
        Serial.println("[WW] CRITICAL: ESP-SR init failed!");
        updateDisplay("WW failed");
        rgbSet(RGB_BRIGHTNESS, 0, 0);
    }

    setupBLE();

    psram_stats();
    Serial.println("[MAIN] Ready. Volume=50% by default. Send {\"type\":\"volume\",\"value\":N} to change.");
}

// ==================== LOOP ====================
void loop() {
    wifiTick();
    if (wsStarted) wsClient.loop();

    rgbTick();

    static unsigned long lastClock = 0;
    static bool lastBusy = false;
    bool busy = recording || audio.mode != AUDIO_IDLE;

    if (busy != lastBusy) {
        lastBusy = busy;
        if (!busy) {
            updateDisplay("Ready (listening)");
        }
    } else if (millis() - lastClock >= 1000 && !busy) {
        lastClock = millis();
        updateDisplay("Ready (listening)");
    }

    if (emotionActive) {
        static unsigned long lastEmoDraw = 0;
        unsigned long now = millis();
        bool shouldDraw = false;

        if (emotionDirty) {
            emotionDirty = false;
            shouldDraw = true;
        } else if (emotionName == "music" || emotionName == "joy" ||
                   emotionName == "heart") {
            if (now - lastEmoDraw >= EMOTION_BLINK_MS) {
                shouldDraw = true;
            }
        }

        if (shouldDraw) {
            lastEmoDraw = now;
            if (!busy) updateDisplay("Ready (listening)");
        }

        if (now - emotionAt > EMOTION_HOLD_MS) {
            emotionActive = false;
            emotionDirty = true;
            if (!busy) updateDisplay("Ready (listening)");
        }
    }

    bool cooldownPassed = (millis() - lastPlaybackEnd > WAKE_COOLDOWN_MS);

    if (!recording && audio.mode == AUDIO_IDLE && wsConnected &&
        cooldownPassed && afe_data) {
        if (pollWakeWord_ESP_SR()) {
            recordAndSend();
        }
    }

    delay(5);
}
