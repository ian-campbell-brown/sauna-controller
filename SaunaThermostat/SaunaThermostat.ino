#include <Arduino.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// --------------------------------------------------
// Message definitions (must match the control unit)
// --------------------------------------------------
const char HEATER_MESSAGE    = 'H';
const char TIMER_MESSAGE     = 'T';
const char STATUS_MESSAGE    = 'S';
const char MESSAGE_SEPARATOR = '|';

// --------------------------------------------------
// Pin assignments
// --------------------------------------------------
const int TEMP_PIN = 13;      // DS18B20 data pin for primary thermometer
const int TEMP_POWER_PIN = 12; // DS18B20 power pin (kept HIGH)
const int SCD30_POWER_PIN = 53; // SCD30 sensor power pin (kept HIGH, always on)

const int LIGHT_ENCODER_GND_PIN = 36;  // encoder ground (active low)
const int LIGHT_ENCODER_POWER_PIN = 38; // encoder power pin (kept HIGH)
const int LIGHT_ENCODER_SW_PIN = 2;    // encoder button switch
const int LIGHT_ENCODER_DT_PIN = 30;   // encoder data pin
const int LIGHT_ENCODER_CLK_PIN = 19;  // encoder clock pin

const int TIME_ENCODER_BUTTON_PIN = 3;  // time encoder push button
const int TIME_ENCODER_DT_PIN = 33;     // time encoder data pin
const int TIME_ENCODER_CLK_PIN = 18;    // time encoder clock pin
const int TIME_ENCODER_POWER_PIN = 37;  // time encoder power pin (kept HIGH)
const int TIME_ENCODER_GND_PIN = 35;    // time encoder ground pin

const int DIAL_PIN = A1;      // rotary dial / potentiometer for setpoint (unused if time encoder is active)

// DS18B20 sensor
OneWire oneWire1(TEMP_PIN);
DallasTemperature sensor1(&oneWire1);

// --------------------------------------------------
// Timing
// --------------------------------------------------
const unsigned long UPDATE_INTERVAL        = 2000;  // ms between display updates
const unsigned long HEATER_UPDATE_INTERVAL = 10000; // ms between heater messages
const unsigned long LIGHT_RESEND_INTERVAL  = 15000; // ms between periodic light resends
const unsigned long TEMP_READ_INTERVAL     = 5000;  // ms between DS18B20 conversions
const unsigned long DS18B20_CONV_MS        = 750UL; // 12-bit conversion time
const float         CO2_CALIBRATION_OFFSET      = 348.0f; // ppm subtracted from raw SCD30 reading
const float         HUMIDITY_CALIBRATION_OFFSET =   5.0f; // % added to raw SCD30 reading
unsigned long lastUpdate = 0;
unsigned long lastHeaterUpdate = 0;
unsigned long lastLightResend = 0;
unsigned long lastTempRequest  = 0;
unsigned long lastStatusSend   = 0;
const unsigned long STATUS_SEND_INTERVAL = 5000UL;
static String        g_rxFromController = "";
static unsigned long g_rxLastCharMs     = 0;
static bool          g_tempRequested  = false;
static unsigned long g_tempRequestMs  = 0;

// --------------------------------------------------
// Sensor data storage
// --------------------------------------------------
float lastCO2 = 0.0;
float lastHumidity = 0.0;
uint8_t consecutiveBadTemp = 0;
uint8_t consecutiveBadCO2 = 0;
uint8_t consecutiveBadHumidity = 0;
static bool          g_scd30InitPending   = false;
static unsigned long g_scd30InitMs        = 0;
const  unsigned long SCD30_BOOT_MS        = 500UL;
const  unsigned long SCD30_RETRY_INTERVAL = 30000UL;
const  uint8_t       SCD30_BAD_READ_LIMIT = 5;
float   currentTempC = 0.0;
uint8_t currentPriority = 0;
bool    currentEmergency = false;
bool    g_heaterOn = false;
const float HEATER_HYSTERESIS_C = 1.5f;

// light dimmer control
bool adjustOutsideLights = false;
int insideLightLevel = 50;   // percent
int outsideLightLevel = 50;  // percent
int lastEncoderClkState = HIGH;
int lastSentInsideLightLevel = -1;
int lastSentOutsideLightLevel = -1;
const char INSIDE_LIGHT_MESSAGE = 'I';
const char OUTSIDE_LIGHT_MESSAGE = 'O';
unsigned long lastLightAdjustmentTime = 0;  // track when light adjustments last occurred
const unsigned long LIGHT_ADJUSTMENT_DISPLAY_DURATION = 5000;  // show light display for 5 seconds after adjustment

bool adjustTimerMode = true; // true = encoder adjusts timer (default), false = encoder adjusts setpoint
float temperatureSetpoint = 60.0; // degrees C
float timerMinutes = 0.0;         // timer duration in minutes
unsigned long timerRemainingMs = 0;
unsigned long lastTimerUpdate = 0;
bool saunaOn = false;            // heater + lights currently running
bool delayActive = false;        // delay countdown in progress
unsigned long saunaStartTime = 0;
unsigned long lastAnyInputTime = 0;
unsigned long g_startOfDaySeconds = 0;
static bool g_screenOn = true;

const unsigned long MAX_SAUNA_ON_MS      = 150UL * 60UL * 1000UL; // 2.5h safety shutoff
const unsigned long SCREEN_WAKE_DURATION = 5000UL;
const unsigned long LONG_PRESS_MS        = 800UL;

int lastTimeEncoderClkState = HIGH;
unsigned long lastTimerEditInput = 0;
const unsigned long TIMER_EDIT_AUTO_EXIT_MS = 5000;
const unsigned long TIMER_FLASH_PERIOD_MS = 500;
const unsigned long TIMER_FLASH_OFF_MS = 100;

// light vs temperature full-screen mode
static bool prevDisplayMode = false;  // false = tempDisplay, true = lightDisplay

enum LabelAlign { LABEL_LEFT, LABEL_CENTER, LABEL_RIGHT };

// Main temperature row: three fixed columns, partial updates
static const uint8_t kTempSlots = 3;
static const uint8_t kTempTextSize = 3;
static char s_prevTempChars[kTempSlots + 1];
static bool s_tempLayoutReady = false;
static bool s_forceFullTempRedraw = true;
static int16_t s_tempSlotOriginX;
static int16_t s_tempBaselineY;
static int16_t s_tempSlotStep;
static int16_t s_tempEraseY;
static uint16_t s_tempEraseH;
static uint16_t s_tempSlotEraseW;

// Corner labels (setpoint TL, timer TR, CO2 BL, humidity BR) — 12pt bold font.
static char s_prevSetStr[8] = "";
static char s_prevTimerStr[10] = "";
static char s_prevCo2Str[8] = "";
static char s_prevHumStr[8] = "";
static bool s_forceCornerRedraw = true;
static bool s_prevSetVisible = true;    // last drawn state of setpoint flash


// --------------------------------------------------
// Display configuration (SPI TFT using Adafruit ST7789)
// --------------------------------------------------
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeMonoBold18pt7b.h>
#include <Adafruit_ST7789.h>
#include <Adafruit_SCD30.h>

// SPI display wiring according to your screen connections
#define TFT_CS   10
#define TFT_DC    7
#define TFT_RST   8
#define TFT_BL    5

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
Adafruit_SCD30 scd30;
// Only touch SCD30 after successful init + continuous mode (avoid I2C hangs / resets).
static bool g_scd30Ready = false;

// color definitions (16-bit RGB565)
#define BLACK   0x0000
#define WHITE   0xFFFF
#define RED     0xF800
#define GREEN   0x07E0
#define BLUE    0x001F
#define CYAN    0x07FF
#define YELLOW  0xFFE0
#define ORANGE  0xFD20
#define COPPER  0xB386

// --------------------------------------------------
// Helper functions
// --------------------------------------------------

void requestTemperature()
{
    sensor1.setWaitForConversion(false);
    sensor1.requestTemperatures();
    g_tempRequested = true;
    g_tempRequestMs = millis();
}

void maybeReadTemperature()
{
    if (!g_tempRequested) return;
    if (millis() - g_tempRequestMs < DS18B20_CONV_MS) return;
    float t = sensor1.getTempCByIndex(0);
    if (t != DEVICE_DISCONNECTED_C) {
        currentTempC = t - 4.0f;
        consecutiveBadTemp = 0;
    } else {
        consecutiveBadTemp++;
    }
    g_tempRequested = false;
}

// convert raw analog reading from the dial to a setpoint in °C (40-80°C range)
float analogToSetpoint(int raw)
{
    // map 0-1023 to 40-80°C
    return constrain(map(raw, 0, 1023, 40, 80), 40.0, 80.0);
}

void sendLightMessage(char target, int level)
{
    int v = constrain(level, 0, 100);
    char buf[7];
    snprintf(buf, sizeof(buf), "%c%03d%c", target, v, MESSAGE_SEPARATOR);
    Serial3.print(buf);
}

void maybeSendLightMessage()
{
    unsigned long now = millis();
    if (now - lastLightResend >= LIGHT_RESEND_INTERVAL) {
        lastLightResend = now;
        sendLightMessage(INSIDE_LIGHT_MESSAGE,   insideLightLevel);
        sendLightMessage(OUTSIDE_LIGHT_MESSAGE,  outsideLightLevel);
        lastSentInsideLightLevel  = insideLightLevel;
        lastSentOutsideLightLevel = outsideLightLevel;
        return;
    }

    if (adjustOutsideLights)
        maybeSendLight(OUTSIDE_LIGHT_MESSAGE, outsideLightLevel,  lastSentOutsideLightLevel);
    else
        maybeSendLight(INSIDE_LIGHT_MESSAGE,  insideLightLevel,   lastSentInsideLightLevel);
}


void processLightEncoder(unsigned long now)
{
    static bool lastSwitchState = HIGH;
    if (buttonPressed(LIGHT_ENCODER_SW_PIN, lastSwitchState)) {
        adjustOutsideLights = !adjustOutsideLights;
        lastLightAdjustmentTime = now;
        lastAnyInputTime = now;
    }

    int delta = readEncoderDelta(LIGHT_ENCODER_CLK_PIN, LIGHT_ENCODER_DT_PIN, lastEncoderClkState);
    if (delta != 0) {
        int step = delta * 5;
        if (adjustOutsideLights) outsideLightLevel = constrain(outsideLightLevel + step, 0, 100);
        else                      insideLightLevel  = constrain(insideLightLevel  + step, 0, 100);
        lastLightAdjustmentTime = now;
        lastAnyInputTime = now;
    }
}

void turnSaunaOn(unsigned long now)
{
    saunaOn = true;
    delayActive = false;
    timerRemainingMs = 0;
    timerMinutes = 0.0f;
    lastTimerEditInput = 0;
    saunaStartTime = now;
    s_forceCornerRedraw = true;
}

void turnSaunaOff(unsigned long now)
{
    saunaOn = false;
    delayActive = false;
    timerRemainingMs = 0;
    timerMinutes = 0.0f;
    saunaStartTime = 0;
    lastTimerEditInput = 0;
    g_heaterOn = false;
    s_forceCornerRedraw = true;
}

void exitTimerEditMode(unsigned long now)
{
    if (!adjustTimerMode) return;
    adjustTimerMode = false;
    lastTimerUpdate = now;
}

void processTimeEncoder(unsigned long now)
{
    static bool lastButtonState = HIGH;
    static unsigned long buttonDownTime = 0;
    static bool longPressFired = false;

    bool btnState = digitalRead(TIME_ENCODER_BUTTON_PIN);

    if (lastButtonState == HIGH && btnState == LOW) {
        buttonDownTime = now;
        longPressFired = false;
        lastAnyInputTime = now;
    }
    if (btnState == LOW && !longPressFired && (now - buttonDownTime) >= LONG_PRESS_MS) {
        longPressFired = true;
        if (saunaOn) turnSaunaOff(now);
        else         turnSaunaOn(now);
    }
    if (lastButtonState == LOW && btnState == HIGH) {
        if (!longPressFired) {
            if (adjustTimerMode) { exitTimerEditMode(now); lastTimerEditInput = now; }
            else                  { adjustTimerMode = true; }
        }
        buttonDownTime = 0;
        longPressFired = false;
    }
    lastButtonState = btnState;

    int dir = readEncoderDelta(TIME_ENCODER_CLK_PIN, TIME_ENCODER_DT_PIN, lastTimeEncoderClkState);
    if (dir != 0) {
        lastAnyInputTime = now;
        if (adjustTimerMode) {
            long curMs = (long)timerRemainingMs;
            long newMs;
            if (dir > 0)  newMs = ((curMs / 30000L) + 1L) * 30000L;
            else          newMs = ((curMs - 1L) / 30000L) * 30000L;
            newMs = constrain(newMs, 0L, 180L * 60000L);
            timerRemainingMs = (unsigned long)newMs;
            timerMinutes     = (float)newMs / 60000.0f;
            delayActive      = false;   // reset arm on edit
            lastTimerEditInput = now;
        } else {
            temperatureSetpoint = constrain(temperatureSetpoint + (float)dir, 40.0, 80.0);
        }

    }
}

void updateTimer(unsigned long now)
{
    // 2.5h safety shutoff
    if (saunaOn && saunaStartTime > 0 && (now - saunaStartTime) >= MAX_SAUNA_ON_MS) {
        turnSaunaOff(now);
        return;
    }

    // Setpoint edit mode: auto-return to timer mode after idle.
    if (!adjustTimerMode && (now - lastTimerEditInput) >= TIMER_EDIT_AUTO_EXIT_MS) {
        adjustTimerMode = true;
    }

    // Pause countdown while user is actively editing the timer value.
    bool recentlyEditing = adjustTimerMode && lastTimerEditInput > 0 &&
                           (now - lastTimerEditInput) < TIMER_EDIT_AUTO_EXIT_MS;
    if (recentlyEditing) {
        lastTimerUpdate = now;
        return;
    }

    // Auto-arm delay after 5s idle with a non-zero value set.
    if (adjustTimerMode && !delayActive && !saunaOn &&
        lastTimerEditInput > 0 && timerRemainingMs > 0 &&
        (now - lastTimerEditInput) >= TIMER_EDIT_AUTO_EXIT_MS) {
        delayActive = true;
        lastTimerUpdate = now;
    }

    // Countdown — when it hits 0 the sauna turns on.
    if (delayActive && !saunaOn && timerRemainingMs > 0) {
        if (now - lastTimerUpdate >= 1000) {
            unsigned long elapsed = now - lastTimerUpdate;
            lastTimerUpdate = now;
            timerRemainingMs = (elapsed >= timerRemainingMs) ? 0 : timerRemainingMs - elapsed;
            if (timerRemainingMs == 0) {
                delayActive = false;
                turnSaunaOn(now);
            }
        }
    }
}

void processControlUnitMessage(const String& msg) {
    if (msg.length() < 4 || msg.charAt(0) != TIMER_MESSAGE) return;
    int minutes = constrain((int)strtol(msg.substring(1).c_str(), nullptr, 10), 0, 180);
    if (saunaOn) return;
    unsigned long now = millis();
    if (minutes == 0) {
        delayActive = false;
        timerRemainingMs = 0;
    } else {
        timerRemainingMs = (unsigned long)minutes * 60000UL;
        timerMinutes = (float)minutes;
        delayActive = true;
        lastTimerUpdate = now;
    }
    s_forceCornerRedraw = true;
}

void readControlUnitMessages() {
    while (Serial3.available()) {
        char c = Serial3.read();
        g_rxLastCharMs = millis();
        if (c == MESSAGE_SEPARATOR) {
            processControlUnitMessage(g_rxFromController);
            g_rxFromController = "";
        } else {
            if (g_rxFromController.length() < 16) g_rxFromController += c;
        }
    }
    if (g_rxFromController.length() > 0 && millis() - g_rxLastCharMs > 500)
        g_rxFromController = "";
}

void maybeSendStatus(unsigned long now) {
    if (now - lastStatusSend < STATUS_SEND_INTERVAL) return;
    lastStatusSend = now;
    uint8_t state = saunaOn ? 2 : (delayActive ? 1 : 0);
    int tempI = constrain((int)(currentTempC + 0.5f), 0, 999);
    int setI  = constrain((int)(temperatureSetpoint + 0.5f), 0, 999);
    unsigned long secs = 0;
    if (saunaOn && saunaStartTime > 0)
        secs = constrain((millis() - saunaStartTime) / 1000UL, 0UL, 99999UL);
    else if (delayActive)
        secs = constrain(timerRemainingMs / 1000UL, 0UL, 99999UL);
    char buf[18];
    snprintf(buf, sizeof(buf), "%c%d%03d%03d%05lu%c",
             STATUS_MESSAGE, state, tempI, setI, secs, MESSAGE_SEPARATOR);
    Serial3.print(buf);
}

// build and transmit a heater message over the serial link.
// format is: <type><hex-value><separator>
// the library running on the control unit expects three characters
// (e.g. "H7F|" for priority 127) and will act accordingly.
void sendHeaterMessage(uint8_t priority)
{
    static const char kHex[] = "0123456789ABCDEF";
    char buf[5];
    buf[0] = HEATER_MESSAGE;
    buf[1] = kHex[(priority >> 4) & 0x0F];
    buf[2] = kHex[priority & 0x0F];
    buf[3] = MESSAGE_SEPARATOR;
    buf[4] = '\0';
    Serial3.print(buf);
}

void drawHeatIndicator() {
    static int8_t last = -1;
    int8_t on = (currentPriority > 0 && !currentEmergency) ? 1 : 0;
    if (on == last) return;
    tft.fillRect(tft.width() - 5, 0, 5, 5, on ? RED : BLACK);
    last = on;
}

// Helper function to clear a text region and redraw it
void clearTextRegion(uint16_t x, uint16_t y, uint16_t width, uint16_t height) {
    tft.fillRect(x, y, width, height, BLACK);
}

static void ensureTempReadoutLayout()
{
    if (s_tempLayoutReady) {
        return;
    }
    tft.setFont(&FreeMonoBold18pt7b);
    tft.setTextSize(kTempTextSize);

    const int16_t probeX = tft.width() / 2;
    const int16_t screenH = tft.height();
    const int16_t screenW = tft.width();

    int16_t probeBaseline = screenH / 2 + 32;

    int16_t ax1, ay1, bx1, by1;
    uint16_t wa, ha, wb, hb;
    tft.getTextBounds("0", probeX, probeBaseline, &ax1, &ay1, &wa, &ha);
    tft.getTextBounds("00", probeX, probeBaseline, &bx1, &by1, &wb, &hb);
    (void)ax1;
    (void)bx1;
    (void)by1;
    int16_t advance = (int16_t)(wb - wa);
    if (advance < 1) {
        advance = (int16_t)wa;
    }
    if (wa < 4 || advance < 4) {
        wa = 24;
        advance = 24;
    }
    s_tempSlotStep = advance;
    s_tempSlotEraseW = (uint16_t)advance + 8;

    int16_t top;
    int16_t bot;
    int16_t qx1, qy1;
    uint16_t qw, qh;

#define MERGE_EXTENTS(baseline) \
    tft.getTextBounds("0", probeX, (baseline), &qx1, &qy1, &qw, &qh); \
    top = qy1; \
    bot = qy1 + (int16_t)qh; \
    tft.getTextBounds(".", probeX, (baseline), &qx1, &qy1, &qw, &qh); \
    if (qy1 < top) top = qy1; \
    if (qy1 + (int16_t)qh > bot) bot = qy1 + (int16_t)qh; \
    tft.getTextBounds("-", probeX, (baseline), &qx1, &qy1, &qw, &qh); \
    if (qy1 < top) top = qy1; \
    if (qy1 + (int16_t)qh > bot) bot = qy1 + (int16_t)qh; \
    if (bot < top) { int16_t _t = top; top = bot; bot = _t; }

    MERGE_EXTENTS(probeBaseline);
    int16_t rowMid = (top + bot) / 2;
    s_tempBaselineY = probeBaseline + (screenH / 2 - rowMid);

    MERGE_EXTENTS(s_tempBaselineY);

#undef MERGE_EXTENTS

    int16_t span = bot - top;
    if (span < 12) {
        span = (ha > 12) ? (int16_t)ha : 24;
    }
    if (span > 120) {
        span = 120;
    }
    int16_t eraseY = top - 4;
    if (eraseY < 0) {
        eraseY = 0;
    }
    s_tempEraseY = eraseY;
    s_tempEraseH = (uint16_t)(span + 8);
    if (s_tempEraseH > 120) {
        s_tempEraseH = 120;
    }

    int16_t totalW = (kTempSlots - 1) * s_tempSlotStep + (int16_t)wa;
    s_tempSlotOriginX = (screenW - totalW - 75) / 2;
    if (s_tempSlotOriginX < 0) {
        s_tempSlotOriginX = 0;
    }

    s_tempLayoutReady = true;
}

// Three chars, displayed range 0–999 °C (no printf, no decimals).
static void formatTempLine(char line[kTempSlots + 1], float tempC)
{
    if (tempC < 0.0f) {
        tempC = 0.0f;
    }
    if (tempC > 999.0f) {
        tempC = 999.0f;
    }

    unsigned long whole = (unsigned long)(tempC + 0.5f);
    if (whole > 999UL) {
        whole = 999UL;
    }

    char core[kTempSlots + 1];
    uint8_t cl = 0;
    if (whole == 0UL) {
        core[cl++] = '0';
    } else {
        char rev[kTempSlots];
        uint8_t rn = 0;
        unsigned long w = whole;
        while (w > 0UL && rn < sizeof(rev)) {
            rev[rn++] = (char)('0' + (w % 10UL));
            w /= 10UL;
        }
        while (rn > 0) {
            core[cl++] = rev[--rn];
        }
    }
    core[cl] = '\0';

    uint8_t coreLen = cl;
    if (coreLen > kTempSlots) {
        coreLen = kTempSlots;
    }
    uint8_t pad = (uint8_t)(kTempSlots - coreLen);
    uint8_t pos = 0;
    for (; pos < pad; pos++) {
        line[pos] = ' ';
    }
    for (uint8_t j = 0; j < coreLen; j++) {
        line[pos++] = core[j];
    }
    line[kTempSlots] = '\0';
}

static void drawCornerLabels(float setpointC, float co2, float humidity)
{
    char setBuf[8];
    int setI = (int)(setpointC + 0.5f);
    if (setI < 0) setI = 0;
    if (setI > 999) setI = 999;
    snprintf(setBuf, sizeof(setBuf), "%d", setI);

    char timerBuf[10];
    if (saunaOn) {
        unsigned long elapsed = (millis() - saunaStartTime) / 1000UL;
        unsigned long hh = elapsed / 3600UL;
        unsigned long mm = (elapsed % 3600UL) / 60UL;
        unsigned long ss = elapsed % 60UL;
        if (hh > 0UL)
            snprintf(timerBuf, sizeof(timerBuf), "%lu:%02lu:%02lu", hh, mm, ss);
        else
            snprintf(timerBuf, sizeof(timerBuf), "%02lu:%02lu", mm, ss);
    } else {
        unsigned long totalSec = timerRemainingMs / 1000UL;
        unsigned long th = totalSec / 3600UL;
        unsigned long tm = (totalSec % 3600UL) / 60UL;
        unsigned long ts = totalSec % 60UL;
        if (th > 9UL) th = 9UL;
        if (th > 0UL) {
            snprintf(timerBuf, sizeof(timerBuf), "%lu:%02lu:%02lu", th, tm, ts);
        } else {
            snprintf(timerBuf, sizeof(timerBuf), "%02lu:%02lu", tm, ts);
        }
    }

    char co2Buf[8];
    int co2i = (int)(co2 + 0.5f);
    if (co2i < 0) co2i = 0;
    if (co2i > 9999) co2i = 9999;
    snprintf(co2Buf, sizeof(co2Buf), "%d", co2i);

    char humBuf[8];
    int humi = (int)(humidity + 0.5f);
    if (humi < 0) humi = 0;
    if (humi > 100) humi = 100;
    snprintf(humBuf, sizeof(humBuf), "%d%%", humi);

    if (s_forceCornerRedraw) {
        s_prevSetStr[0] = '\0';
        s_prevTimerStr[0] = '\0';
        s_prevCo2Str[0] = '\0';
        s_prevHumStr[0] = '\0';
        s_prevSetVisible = true;
        s_forceCornerRedraw = false;
    }

    // Flash the setpoint corner while the user is editing it (!adjustTimerMode = setpoint edit mode).
    bool setVisible = true;
    if (!adjustTimerMode) {
        unsigned long phase = millis() % TIMER_FLASH_PERIOD_MS;
        setVisible = (phase >= TIMER_FLASH_OFF_MS);
    }
    bool setFlashChanged = (setVisible != s_prevSetVisible);

    bool setChanged = (strcmp(setBuf, s_prevSetStr) != 0) || setFlashChanged;
    bool timerChanged = (strcmp(timerBuf, s_prevTimerStr) != 0);
    bool co2Changed = (strcmp(co2Buf, s_prevCo2Str) != 0);
    bool humChanged = (strcmp(humBuf, s_prevHumStr) != 0);
    if (!setChanged && !timerChanged && !co2Changed && !humChanged) {
        return;
    }

    tft.setFont(&FreeMonoBold18pt7b);
    tft.setTextSize(1);
    tft.setTextWrap(false);
    tft.setTextColor(COPPER);

    const int16_t scrW = tft.width();
    const int16_t scrH = tft.height();
    const int16_t topBaselineY = 30;
    const int16_t bottomBaselineY = scrH - 11;
    const int16_t leftX = 11;
    const int16_t rightMargin = 11;

    int16_t bx, by;
    uint16_t bw, bh;

    if (timerChanged) {
        size_t curLen = strlen(timerBuf);
        size_t prevLen = strlen(s_prevTimerStr);
        bool formatChanged = (curLen != prevLen);

        // Monospace cell width: width("00") - width("0") = one glyph advance.
        int16_t ax1, ay1, bxa1, bya1;
        uint16_t aw, ahh, bwa, bha;
        tft.getTextBounds("0", 0, topBaselineY, &ax1, &ay1, &aw, &ahh);
        tft.getTextBounds("00", 0, topBaselineY, &bxa1, &bya1, &bwa, &bha);
        int16_t advance = (int16_t)bwa - (int16_t)aw;
        if (advance < 4) advance = (int16_t)aw;

        // Per-char vertical bounds (use full numeric+colon line for safety).
        int16_t vy1;
        uint16_t vh;
        {
            int16_t _vx;
            uint16_t _vw;
            tft.getTextBounds("0:9", 0, topBaselineY, &_vx, &vy1, &_vw, &vh);
        }

        // Centered start X for the current string.
        int16_t tx, ty;
        uint16_t tw, thb;
        tft.getTextBounds(timerBuf, 0, topBaselineY, &tx, &ty, &tw, &thb);
        int16_t startX = (scrW - (int16_t)tw) / 2 - tx;

        if (formatChanged) {
            // Format changed → clear the whole timer band and redraw.
            tft.getTextBounds("9:59:59", 0, topBaselineY, &bx, &by, &bw, &bh);
            tft.fillRect((scrW - (int16_t)bw) / 2, by, bw, bh, BLACK);
            tft.setCursor(startX, topBaselineY);
            tft.print(timerBuf);
        } else {
            // Same length + visible: only repaint the digits that changed.
            for (size_t i = 0; i < curLen; i++) {
                if (timerBuf[i] == s_prevTimerStr[i]) continue;
                int16_t charX = startX + (int16_t)i * advance;
                tft.fillRect(charX, vy1, advance, vh, BLACK);
                tft.setCursor(charX, topBaselineY);
                tft.write((unsigned char)timerBuf[i]);
            }
        }
        strncpy(s_prevTimerStr, timerBuf, sizeof(s_prevTimerStr) - 1);
        s_prevTimerStr[sizeof(s_prevTimerStr) - 1] = '\0';
    }

    if (setChanged) {
        if (setFlashChanged && !setVisible) {
            // Visibility just turned off — erase the label area.
            int16_t sx, sy; uint16_t sw, sh;
            tft.getTextBounds("999", 0, bottomBaselineY, &sx, &sy, &sw, &sh);
            tft.fillRect((tft.width() - (int16_t)sw) / 2, sy, sw, sh, BLACK);
        } else if (setVisible) {
            drawSimpleLabel(bottomBaselineY, 0, LABEL_CENTER, setBuf, "999", s_prevSetStr, sizeof(s_prevSetStr));
        }
        s_prevSetVisible = setVisible;
    }
    if (co2Changed)
        drawSimpleLabel(bottomBaselineY, leftX,       LABEL_LEFT,   co2Buf,  "9999", s_prevCo2Str, sizeof(s_prevCo2Str));
    if (humChanged)
        drawSimpleLabel(bottomBaselineY, rightMargin, LABEL_RIGHT,  humBuf,  "100%", s_prevHumStr, sizeof(s_prevHumStr));

    tft.setFont();
}

// Display temperature and system information
void tempDisplay(float tempC, float setpointC, uint8_t priority, bool emergency, float co2, float humidity)
{
    (void)priority;
    (void)emergency;

    char line[kTempSlots + 1];
    if (tempC == -127.0) {
        line[0] = '-';
        line[1] = '-';
        line[2] = '-';
        line[3] = '\0';
    } else {
        formatTempLine(line, tempC);
    }

    if (s_forceFullTempRedraw) {
        for (uint8_t i = 0; i < kTempSlots; i++) {
            s_prevTempChars[i] = '\0';
        }
        s_prevTempChars[kTempSlots] = '\0';
        s_forceFullTempRedraw = false;
    }

    ensureTempReadoutLayout();

    tft.setFont(&FreeMonoBold18pt7b);
    tft.setTextSize(kTempTextSize);
    tft.setTextWrap(false);
    tft.setTextColor(COPPER);

    uint8_t dirty[kTempSlots];
    for (uint8_t i = 0; i < kTempSlots; i++) {
        dirty[i] = (line[i] != s_prevTempChars[i]) ? 1 : 0;
    }

    const int16_t padX = 4;
    const int16_t padY = 2;
    const int16_t scrW = tft.width();
    const int16_t scrH = tft.height();

    for (uint8_t i = 0; i < kTempSlots; i++) {
        if (!dirty[i]) {
            continue;
        }
        int16_t x = s_tempSlotOriginX + (int16_t)i * s_tempSlotStep;
        int32_t x0 = (int32_t)x - padX;
        int32_t y0 = (int32_t)s_tempEraseY - padY;
        int32_t w0 = (int32_t)s_tempSlotEraseW;
        int32_t h0 = (int32_t)s_tempEraseH + 2 * (int32_t)padY;
        if (x0 < 0) {
            w0 += x0;
            x0 = 0;
        }
        if (y0 < 0) {
            h0 += y0;
            y0 = 0;
        }
        if (x0 + w0 > scrW) {
            w0 = (int32_t)scrW - x0;
        }
        if (y0 + h0 > scrH) {
            h0 = (int32_t)scrH - y0;
        }
        if (w0 > 0 && h0 > 0) {
            tft.fillRect((int16_t)x0, (int16_t)y0, (int16_t)w0, (int16_t)h0, BLACK);
        }
    }
    for (uint8_t i = 0; i < kTempSlots; i++) {
        if (!dirty[i]) {
            continue;
        }
        int16_t x = s_tempSlotOriginX + (int16_t)i * s_tempSlotStep;
        tft.drawChar(x, s_tempBaselineY, (unsigned char)line[i], COPPER, BLACK, kTempTextSize);
        s_prevTempChars[i] = line[i];
    }
    s_prevTempChars[kTempSlots] = '\0';

    tft.setFont();

    drawCornerLabels(setpointC, co2, humidity);
    drawHeatIndicator();
}

// Display light adjustment controls
void lightDisplay()
{
    // Get current light level being adjusted
    int currentLevel = adjustOutsideLights ? outsideLightLevel : insideLightLevel;
    
    tft.setTextWrap(false);
    // Display "Inside" or "Outside" at top in 25 pixel font.
    // Pass BLACK as background so old glyph pixels are overwritten in place.
    tft.setTextSize(5);
    tft.setTextColor(WHITE, BLACK);
    tft.setCursor(40, 20);
    // Pad to 7 chars so "Inside " erases the trailing 'e' left by "Outside".
    tft.print(adjustOutsideLights ? "Outside" : "Inside ");

    // Display light percentage in middle in 50 pixel font
    tft.setTextSize(10);
    tft.setTextColor(CYAN, BLACK);
    tft.setCursor(70, 150);
    // Pad with spaces for alignment; opaque BG makes spaces erase prior digits.
    if (currentLevel < 10) tft.print("  ");
    else if (currentLevel < 100) tft.print(" ");
    tft.print(currentLevel);
}

bool shouldScreenBeOn(unsigned long now) {
    return saunaOn || delayActive || (lastAnyInputTime > 0 && (now - lastAnyInputTime) < SCREEN_WAKE_DURATION);
}

void updateBacklight(unsigned long now) {
    bool wantOn = shouldScreenBeOn(now);
    if (wantOn == g_screenOn) return;
    if (wantOn) {
        digitalWrite(TFT_BL, HIGH);
        g_screenOn = true;
        // Re-init sensors after sleep
        g_tempRequested = false;
        lastTempRequest = 0;
        initSensors();
        // Force full display redraw
        tft.fillScreen(BLACK);
        s_forceFullTempRedraw = true;
        s_tempLayoutReady = false;
        s_forceCornerRedraw = true;
    } else {
        digitalWrite(TFT_BL, LOW);
        g_screenOn = false;
        g_tempRequested = false;
    }
}

// Manages display mode switching with full screen wipes
void updateDisplay(float tempC, float setpointC, uint8_t priority, bool emergency, float co2, float humidity)
{
    unsigned long now = millis();
    updateBacklight(now);
    if (!g_screenOn) return;

    bool inLightAdjustmentMode = (lastLightAdjustmentTime != 0) &&
        ((now - lastLightAdjustmentTime) < LIGHT_ADJUSTMENT_DISPLAY_DURATION);
    
    // Check if mode changed and perform full screen wipe
    if (inLightAdjustmentMode != prevDisplayMode) {
        tft.fillScreen(BLACK);
        if (!inLightAdjustmentMode) {
            s_forceFullTempRedraw = true;
            s_tempLayoutReady = false;
            s_forceCornerRedraw = true;
            // Reset the inside/outside selector so the next adjustment session
            // always starts on the inside light.
            adjustOutsideLights = false;
        }
        prevDisplayMode = inLightAdjustmentMode;
    }
    
    // Route to appropriate display function
    if (inLightAdjustmentMode) {
        lightDisplay();
    } else {
        tempDisplay(tempC, setpointC, priority, emergency, co2, humidity);
    }
}

// --------------------------------------------------
// Shared helpers
// --------------------------------------------------

// Returns true once on the falling edge of a digital pin; updates lastState.
bool buttonPressed(int pin, bool& lastState) {
    bool state = digitalRead(pin);
    bool pressed = (lastState == HIGH && state == LOW);
    lastState = state;
    return pressed;
}

// Returns -1, 0, or +1 based on encoder rotation; updates lastClk.
int readEncoderDelta(int clkPin, int dtPin, int& lastClk) {
    int clk = digitalRead(clkPin);
    int delta = 0;
    if (lastClk == HIGH && clk == LOW) {
        delta = (digitalRead(dtPin) == HIGH) ? 1 : -1;
    }
    lastClk = clk;
    return delta;
}

// Erases the max-width bounding box for a corner label, redraws the new text,
// and updates the prev-string buffer. Font/color must be set by caller.
void drawSimpleLabel(int16_t baseline, int16_t margin, LabelAlign align,
                     const char* text, const char* maxText,
                     char* prevBuf, size_t prevBufSize) {
    const int16_t scrW = tft.width();
    int16_t bx, by; uint16_t bw, bh;
    int16_t tx, ty; uint16_t tw, th;
    tft.getTextBounds(maxText, 0, baseline, &bx, &by, &bw, &bh);
    tft.getTextBounds(text,    0, baseline, &tx, &ty, &tw, &th);

    int16_t eraseX, cursorX;
    if (align == LABEL_LEFT) {
        eraseX  = margin + bx;
        cursorX = margin;
    } else if (align == LABEL_CENTER) {
        eraseX  = (scrW - (int16_t)bw) / 2;
        cursorX = (scrW - (int16_t)tw) / 2 - tx;
    } else {
        eraseX  = scrW - margin - (int16_t)bw;
        cursorX = scrW - margin - (int16_t)tw;
    }
    tft.fillRect(eraseX, by, bw, bh, BLACK);
    tft.setCursor(cursorX, baseline);
    tft.print(text);
    strncpy(prevBuf, text, prevBufSize - 1);
    prevBuf[prevBufSize - 1] = '\0';
}

// Sends a light message only when the level has changed; updates lastSent.
void maybeSendLight(char target, int level, int& lastSent) {
    if (level != lastSent) {
        sendLightMessage(target, level);
        lastSent = level;
    }
}

// Sets a pin HIGH as a power supply output.
void initPowerPin(int pin) {
    pinMode(pin, OUTPUT);
    digitalWrite(pin, HIGH);
}

// Configures a rotary encoder's power, ground, and signal pins.
void initEncoderPins(int powerPin, int gndPin, int swPin, int dtPin, int clkPin, int& lastClk) {
    initPowerPin(powerPin);
    pinMode(gndPin, OUTPUT); digitalWrite(gndPin, LOW);
    pinMode(swPin,  INPUT_PULLUP);
    pinMode(dtPin,  INPUT_PULLUP);
    pinMode(clkPin, INPUT_PULLUP);
    lastClk = digitalRead(clkPin);
}

// --------------------------------------------------
// Init helpers
// --------------------------------------------------

void initEncoders() {
    initEncoderPins(LIGHT_ENCODER_POWER_PIN, LIGHT_ENCODER_GND_PIN,
                    LIGHT_ENCODER_SW_PIN, LIGHT_ENCODER_DT_PIN, LIGHT_ENCODER_CLK_PIN,
                    lastEncoderClkState);
    initEncoderPins(TIME_ENCODER_POWER_PIN, TIME_ENCODER_GND_PIN,
                    TIME_ENCODER_BUTTON_PIN, TIME_ENCODER_DT_PIN, TIME_ENCODER_CLK_PIN,
                    lastTimeEncoderClkState);
}

void initDisplay() {
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);
    SPI.begin();
    tft.init(240, 320);
    tft.setRotation(1);
    tft.fillScreen(BLACK);

    s_forceFullTempRedraw = true;
    s_tempLayoutReady     = false;
    s_forceCornerRedraw   = true;
    for (uint8_t i = 0; i < kTempSlots; i++) s_prevTempChars[i] = '\0';
    s_prevTempChars[kTempSlots] = '\0';
}

void maybeScd30Init() {
    if (g_scd30Ready) return;

    if (!g_scd30InitPending) {
        if (millis() - g_scd30InitMs >= SCD30_RETRY_INTERVAL) {
            g_scd30InitPending = true;
            g_scd30InitMs      = millis();
        }
        return;
    }

    if (millis() - g_scd30InitMs < SCD30_BOOT_MS) return;

    Wire.clearWireTimeoutFlag();
    if (!scd30.begin() || Wire.getWireTimeoutFlag())                { goto scd30_fail; }
    if (!scd30.startContinuousMeasurement(0) || Wire.getWireTimeoutFlag()) { goto scd30_fail; }
    scd30.setMeasurementInterval(2);
    g_scd30Ready       = true;
    g_scd30InitPending = false;
    consecutiveBadCO2      = 0;
    consecutiveBadHumidity = 0;
    return;

scd30_fail:
    Wire.clearWireTimeoutFlag();
    g_scd30InitPending = false;
    g_scd30InitMs      = millis();
}

void initSensors() {
    initPowerPin(TEMP_POWER_PIN);
    initPowerPin(SCD30_POWER_PIN);
    sensor1.begin();

    g_scd30Ready       = false;
    g_scd30InitPending = true;
    g_scd30InitMs      = millis();
}

void initLink() {
    Serial3.begin(9600);
}

// --------------------------------------------------
// Loop helpers
// --------------------------------------------------

void processEncoders(unsigned long now) {
    processLightEncoder(now);
    processTimeEncoder(now);
}

void sendCommands(unsigned long now) {
    currentEmergency = (currentTempC > 110.0) || (currentTempC == -127.0);

    if (!saunaOn || currentEmergency) {
        g_heaterOn = false;
    } else {
        if (g_heaterOn) {
            g_heaterOn = (currentTempC < temperatureSetpoint);
        } else {
            g_heaterOn = (currentTempC < temperatureSetpoint - HEATER_HYSTERESIS_C);
        }
    }
    currentPriority = g_heaterOn ? 255 : 0;

    if (now - lastHeaterUpdate >= HEATER_UPDATE_INTERVAL) {
        lastHeaterUpdate = now;
        sendHeaterMessage(currentPriority);
    }

    maybeSendStatus(now);

    // Lights at user level when sauna is on or delay is counting down; off otherwise.
    if (saunaOn || delayActive) {
        maybeSendLightMessage();
    } else {
        if (now - lastLightResend >= LIGHT_RESEND_INTERVAL) {
            lastLightResend = now;
            sendLightMessage(INSIDE_LIGHT_MESSAGE,  0);
            sendLightMessage(OUTSIDE_LIGHT_MESSAGE, 0);
        }
    }
}

void updateDisplayFast(unsigned long now) {
    if (!g_screenOn) return;
    static unsigned long lastFastTick = 0;
    if (now - lastFastTick < 200UL) return;
    lastFastTick = now;
    bool inLightMode = (lastLightAdjustmentTime != 0) &&
        ((now - lastLightAdjustmentTime) < LIGHT_ADJUSTMENT_DISPLAY_DURATION);
    if (!inLightMode) drawCornerLabels((float)temperatureSetpoint, lastCO2, lastHumidity);
}

// --------------------------------------------------

void setup()
{
    // Approximate time-of-day from compile time (__TIME__ = "HH:MM:SS")
    {
        int h = (__TIME__[0]-'0')*10 + (__TIME__[1]-'0');
        int m = (__TIME__[3]-'0')*10 + (__TIME__[4]-'0');
        int s = (__TIME__[6]-'0')*10 + (__TIME__[7]-'0');
        g_startOfDaySeconds = (unsigned long)(h*3600 + m*60 + s);
    }

    // Keep screen on for 5s after boot
    lastAnyInputTime = millis();

    Wire.begin();
    Wire.setWireTimeout(3000000UL, true); // 3s I2C timeout, auto-reset bus on hang
    delay(2000); // SCD30 boot time
    initEncoders();
    initDisplay();
    initSensors();
    initLink();
}

void loop()
{
    unsigned long now = millis();

    readControlUnitMessages();
    processEncoders(now);
    updateTimer(now);

    if (g_screenOn) {
        // DS18B20 non-blocking: issue request every 5s, read result after 750ms
        if (!g_tempRequested && (now - lastTempRequest) >= TEMP_READ_INTERVAL) {
            lastTempRequest = now;
            requestTemperature();
        }
        maybeReadTemperature();

        maybeScd30Init();

        // SCD30 poll (non-blocking, reads cached data only when ready)
        if (g_scd30Ready && scd30.dataReady()) {
            if (scd30.read()) {
                lastCO2      = scd30.CO2 - CO2_CALIBRATION_OFFSET;
                lastHumidity = scd30.relative_humidity + HUMIDITY_CALIBRATION_OFFSET;
                consecutiveBadCO2      = 0;
                consecutiveBadHumidity = 0;
            } else {
                consecutiveBadCO2++;
                consecutiveBadHumidity++;
                if (consecutiveBadCO2 >= SCD30_BAD_READ_LIMIT) {
                    g_scd30Ready       = false;
                    g_scd30InitPending = false;
                    g_scd30InitMs      = millis();
                }
            }
        }
    }

    sendCommands(now);

    if (now - lastUpdate >= UPDATE_INTERVAL) {
        lastUpdate = now;
        updateDisplay(currentTempC, temperatureSetpoint, currentPriority, currentEmergency, lastCO2, lastHumidity);
    }

    updateDisplayFast(now);
}
