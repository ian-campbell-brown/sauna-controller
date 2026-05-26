#include <Arduino.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>

// --------------------------------------------------
// Message definitions (must match the control unit)
// --------------------------------------------------
const char HEATER_MESSAGE    = 'H';
const char MESSAGE_SEPARATOR = '|';

// --------------------------------------------------
// Pin assignments
// --------------------------------------------------
const int TEMP_PIN = 13;      // DS18B20 data pin for primary thermometer
const int TEMP_POWER_PIN = 12; // DS18B20 power pin (kept HIGH)
const int SCD30_POWER_PIN = 53; // SCD30 sensor power pin (kept HIGH, always on)

const int LIGHT_ENCODER_GND_PIN = 38;  // encoder ground (active low)
const int LIGHT_ENCODER_POWER_PIN = 40; // encoder power pin (kept HIGH)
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
const unsigned long UPDATE_INTERVAL = 1000; // ms between updates
const unsigned long LOG_INTERVAL = 5000;   // ms between log outputs
unsigned long lastUpdate = 0;
unsigned long lastLog = 0;

// --------------------------------------------------
// Sensor data storage
// --------------------------------------------------
float lastCO2 = 0.0;
float lastHumidity = 0.0;
uint8_t consecutiveBadTemp = 0;
uint8_t consecutiveBadCO2 = 0;
uint8_t consecutiveBadHumidity = 0;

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

bool adjustTimerMode = false; // false = dial adjusts setpoint, true = timer edit mode (countdown paused)
float temperatureSetpoint = 60.0; // degrees C
float timerMinutes = 0.0;         // timer duration in minutes
unsigned long timerRemainingMs = 0;
unsigned long lastTimerUpdate = 0;
bool timerActive = false;
bool timerExpired = false;
bool timerExpireSent = false;
int lastTimeEncoderClkState = HIGH;
unsigned long lastTimerEditInput = 0;  // last button/dial event while in timer edit mode
const unsigned long TIMER_EDIT_AUTO_EXIT_MS = 5000;  // exit edit mode + start countdown after 5s idle
const unsigned long TIMER_FLASH_PERIOD_MS = 500;     // flash cycle length
const unsigned long TIMER_FLASH_OFF_MS = 100;        // off slice within each cycle

// change tracking for logging
static float prevTemperatureSetpoint = -1.0;
static int prevInsideLightLevel = -1;
static int prevOutsideLightLevel = -1;

// light vs temperature full-screen mode
static bool prevDisplayMode = false;  // false = tempDisplay, true = lightDisplay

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
static bool s_prevTimerVisible = true;  // last drawn state of timer flash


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

// I2C scanner to find devices on the bus
void scanI2C() {
    Serial.println("Scanning I2C bus...");
    byte error, address;
    int nDevices = 0;
    for (address = 1; address < 127; address++) {
        Wire.beginTransmission(address);
        error = Wire.endTransmission();
        if (error == 0) {
            Serial.print("I2C device found at address 0x");
            if (address < 16) Serial.print("0");
            Serial.println(address, HEX);
            nDevices++;
        } else if (error == 4) {
            Serial.print("Unknown error at address 0x");
            if (address < 16) Serial.print("0");
            Serial.println(address, HEX);
        }
    }
    if (nDevices == 0) {
        Serial.println("No I2C devices found");
    } else {
        Serial.println("Scan complete");
    }
}

// read temperature from DS18B20 sensor
float readDSTemperature(DallasTemperature& sensor)
{
    static float lastTempC = DEVICE_DISCONNECTED_C;

    sensor.requestTemperatures();
    float tempC = sensor.getTempCByIndex(0);
    if (tempC == DEVICE_DISCONNECTED_C) {
        // retry once in case the bus timing or pull-up slipped
        delay(50);
        sensor.requestTemperatures();
        tempC = sensor.getTempCByIndex(0);
        if (tempC == DEVICE_DISCONNECTED_C) {
            return lastTempC;
        }
    }

    lastTempC = tempC;
    return tempC;
}

// convert raw analog reading from the dial to a setpoint in °C (40-80°C range)
float analogToSetpoint(int raw)
{
    // map 0-1023 to 40-80°C
    return constrain(map(raw, 0, 1023, 40, 80), 40.0, 80.0);
}

// compute a priority value (0-255) based on how far the temperature is from the setpoint.
// - if the difference is >= 10°C we request maximum priority (255)
// - otherwise the value is scaled linearly so that 0°C -> 0, 10°C -> 255
uint8_t computePriority(float tempC, float setpointC)
{
    float diff = fabs(tempC - setpointC);
    if (diff >= 10.0)
    {
        return 0xFF;
    }
    // scale and constrain just in case
    return (uint8_t)constrain((diff / 10.0) * 255.0, 0.0, 255.0);
}

void sendLightMessage(char target, int level)
{
    int v = constrain(level, 0, 100);
    char buf[6];
    buf[0] = target;
    buf[1] = (char)('0' + (v / 10));
    buf[2] = (char)('0' + (v % 10));
    buf[3] = MESSAGE_SEPARATOR;
    buf[4] = '\0';
    Serial3.print(buf);
}

void maybeSendLightMessage()
{
    if (timerExpired) {
        return; // timer expiry forces off state instead
    }

    if (adjustOutsideLights) {
        if (outsideLightLevel != lastSentOutsideLightLevel) {
            sendLightMessage(OUTSIDE_LIGHT_MESSAGE, outsideLightLevel);
            lastSentOutsideLightLevel = outsideLightLevel;
        }
    } else {
        if (insideLightLevel != lastSentInsideLightLevel) {
            sendLightMessage(INSIDE_LIGHT_MESSAGE, insideLightLevel);
            lastSentInsideLightLevel = insideLightLevel;
        }
    }
}

void sendTimerExpiryMessages()
{
    sendHeaterMessage(0);
    sendLightMessage(INSIDE_LIGHT_MESSAGE, 0);
    sendLightMessage(OUTSIDE_LIGHT_MESSAGE, 0);
    timerExpireSent = true;
}

void logChanges()
{
    Serial.print("[");
    Serial.print(millis() / 1000);
    Serial.print("s] Changed: Set=");
    Serial.print(temperatureSetpoint, 1);
    Serial.print("C InLight=");
    Serial.print(insideLightLevel);
    Serial.print("% OutLight=");
    Serial.print(outsideLightLevel);
    Serial.println("%");
}

void processLightEncoder(unsigned long now)
{
    // process light encoder switch toggle
    static bool lastSwitchState = HIGH;
    bool switchState = digitalRead(LIGHT_ENCODER_SW_PIN);
    if (lastSwitchState == HIGH && switchState == LOW) {
        adjustOutsideLights = !adjustOutsideLights;
        lastLightAdjustmentTime = now;  // record adjustment time
    }
    lastSwitchState = switchState;

    // process rotary encoder rotation — fire only on the falling edge of CLK
    // so a full detent (HIGH→LOW→HIGH) produces one event, not two.
    int clkState = digitalRead(LIGHT_ENCODER_CLK_PIN);
    if (lastEncoderClkState == HIGH && clkState == LOW) {
        int step = (digitalRead(LIGHT_ENCODER_DT_PIN) == HIGH) ? 5 : -5;
        if (adjustOutsideLights) {
            outsideLightLevel = constrain(outsideLightLevel + step, 0, 100);
        } else {
            insideLightLevel = constrain(insideLightLevel + step, 0, 100);
        }
        lastLightAdjustmentTime = now;  // record adjustment time

        if (insideLightLevel != prevInsideLightLevel || outsideLightLevel != prevOutsideLightLevel) {
            logChanges();
            prevInsideLightLevel = insideLightLevel;
            prevOutsideLightLevel = outsideLightLevel;
        }
    }
    lastEncoderClkState = clkState;
}

// Exit timer edit mode and (re)start the countdown if the user set a non-zero value.
void exitTimerEditMode(unsigned long now)
{
    if (!adjustTimerMode) return;
    adjustTimerMode = false;
    timerActive = (timerRemainingMs > 0UL);
    timerExpired = false;
    timerExpireSent = false;
    lastTimerUpdate = now;  // resume countdown from this instant
}

void processTimeEncoder(unsigned long now)
{
    // Button click toggles timer edit mode. Entering edit mode pauses the
    // countdown; leaving it (manually or via auto-exit) resumes it.
    static bool lastTimeButtonState = HIGH;
    bool timeButtonState = digitalRead(TIME_ENCODER_BUTTON_PIN);
    if (lastTimeButtonState == HIGH && timeButtonState == LOW) {
        if (adjustTimerMode) {
            exitTimerEditMode(now);
        } else {
            adjustTimerMode = true;
            lastTimerEditInput = now;
        }
    }
    lastTimeButtonState = timeButtonState;

    // process time encoder rotation — fire only on the falling edge of CLK
    // so a full detent (HIGH→LOW→HIGH) produces one event, not two.
    int timeClkState = digitalRead(TIME_ENCODER_CLK_PIN);
    if (lastTimeEncoderClkState == HIGH && timeClkState == LOW) {
        int dir = (digitalRead(TIME_ENCODER_DT_PIN) == HIGH) ? 1 : -1;
        if (adjustTimerMode) {
            // First adjustment from 0 jumps to 45 min as a sane default.
            // Otherwise snap to the next/previous 30-second boundary so a
            // value like 5:34 rounds to 6:00 (up) or 5:30 (down), not 6:04.
            // Capped at 180 min.
            long curMs = (long)timerRemainingMs;
            long newMs;
            if (curMs == 0L) {
                newMs = 45L * 60000L;
            } else if (dir > 0) {
                newMs = ((curMs / 30000L) + 1L) * 30000L;
            } else {
                newMs = ((curMs - 1L) / 30000L) * 30000L;
            }
            if (newMs < 0L) newMs = 0L;
            if (newMs > 180L * 60000L) newMs = 180L * 60000L;
            timerRemainingMs = (unsigned long)newMs;
            timerMinutes = (float)newMs / 60000.0f;
            timerExpired = false;
            timerExpireSent = false;
            lastTimerEditInput = now;
        } else {
            temperatureSetpoint = constrain(temperatureSetpoint + (float)dir, 40.0, 80.0);
        }

        if (temperatureSetpoint != prevTemperatureSetpoint) {
            logChanges();
            prevTemperatureSetpoint = temperatureSetpoint;
        }
    }
    lastTimeEncoderClkState = timeClkState;
}

void updateTimer(unsigned long now)
{
    // While in edit mode, the countdown is paused. Auto-exit (and start
    // the countdown) after TIMER_EDIT_AUTO_EXIT_MS of no button/dial input.
    if (adjustTimerMode) {
        if (now - lastTimerEditInput >= TIMER_EDIT_AUTO_EXIT_MS) {
            exitTimerEditMode(now);
        }
        return;
    }

    if (timerActive && !timerExpired) {
        if (now - lastTimerUpdate >= 1000) {
            unsigned long elapsed = now - lastTimerUpdate;
            lastTimerUpdate = now;
            if (elapsed >= timerRemainingMs) {
                timerRemainingMs = 0;
            } else {
                timerRemainingMs -= elapsed;
            }
            if (timerRemainingMs == 0) {
                timerActive = false;
                timerExpired = true;
            }
        }
    }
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

    // Top-right heat indicator: red 5x5 while heat is being commanded on,
    // cleared on any off message. Repaint every "on" send so a full-screen
    // mode wipe (light↔temp) doesn't leave the indicator missing.
    static int8_t lastHeatIndicator = -1;  // -1=unknown, 0=off, 1=on
    if (priority > 0) {
        tft.fillRect(tft.width() - 5, 0, 5, 5, RED);
        lastHeatIndicator = 1;
    } else if (lastHeatIndicator != 0) {
        tft.fillRect(tft.width() - 5, 0, 5, 5, BLACK);
        lastHeatIndicator = 0;
    }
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
        s_prevTimerVisible = true;
        s_forceCornerRedraw = false;
    }

    // Flash the timer corner while the user is editing the timer.
    bool timerVisible = true;
    if (adjustTimerMode) {
        unsigned long phase = millis() % TIMER_FLASH_PERIOD_MS;
        timerVisible = (phase >= TIMER_FLASH_OFF_MS);
    }
    bool timerFlashChanged = (timerVisible != s_prevTimerVisible);

    bool setChanged = (strcmp(setBuf, s_prevSetStr) != 0);
    bool timerChanged = (strcmp(timerBuf, s_prevTimerStr) != 0) || timerFlashChanged;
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

        if (formatChanged || timerFlashChanged) {
            // Format or visibility flipped → clear the whole timer band.
            tft.getTextBounds("9:59:59", 0, topBaselineY, &bx, &by, &bw, &bh);
            tft.fillRect((scrW - (int16_t)bw) / 2, by, bw, bh, BLACK);
            if (timerVisible) {
                tft.setCursor(startX, topBaselineY);
                tft.print(timerBuf);
            }
        } else if (timerVisible) {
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
        s_prevTimerVisible = timerVisible;
    }

    if (setChanged) {
        tft.getTextBounds("999", 0, bottomBaselineY, &bx, &by, &bw, &bh);
        tft.fillRect((scrW - (int16_t)bw) / 2, by, bw, bh, BLACK);

        int16_t sx, sy;
        uint16_t sw, sh;
        tft.getTextBounds(setBuf, 0, bottomBaselineY, &sx, &sy, &sw, &sh);
        tft.setCursor((scrW - (int16_t)sw) / 2 - sx, bottomBaselineY);
        tft.print(setBuf);
        strncpy(s_prevSetStr, setBuf, sizeof(s_prevSetStr) - 1);
        s_prevSetStr[sizeof(s_prevSetStr) - 1] = '\0';
    }

    if (co2Changed) {
        tft.getTextBounds("9999", leftX, bottomBaselineY, &bx, &by, &bw, &bh);
        tft.fillRect(bx, by, bw, bh, BLACK);
        tft.setCursor(leftX, bottomBaselineY);
        tft.print(co2Buf);
        strncpy(s_prevCo2Str, co2Buf, sizeof(s_prevCo2Str) - 1);
        s_prevCo2Str[sizeof(s_prevCo2Str) - 1] = '\0';
    }

    if (humChanged) {
        tft.getTextBounds("100%", 0, bottomBaselineY, &bx, &by, &bw, &bh);
        int16_t eraseX = scrW - rightMargin - (int16_t)bw;
        tft.fillRect(eraseX, by, bw, bh, BLACK);

        int16_t hx, hy;
        uint16_t hw, hh;
        tft.getTextBounds(humBuf, 0, bottomBaselineY, &hx, &hy, &hw, &hh);
        tft.setCursor(scrW - rightMargin - (int16_t)hw, bottomBaselineY);
        tft.print(humBuf);
        strncpy(s_prevHumStr, humBuf, sizeof(s_prevHumStr) - 1);
        s_prevHumStr[sizeof(s_prevHumStr) - 1] = '\0';
    }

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

// Manages display mode switching with full screen wipes
void updateDisplay(float tempC, float setpointC, uint8_t priority, bool emergency, float co2, float humidity)
{
    unsigned long now = millis();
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

void setup()
{
    // debug console on the USB port
    Serial.begin(115200);
    for (uint16_t i = 0; i < 200 && !Serial; i++) {
        delay(10);
    }

    Serial.println("\n=== Sauna Thermostat Starting ===");

    // initialize I2C bus
    Wire.begin();
    Serial.println("✓ I2C bus initialized");

    // wait for SCD30 to boot (takes ~2 seconds after power on)
    delay(2000);

    // scan I2C bus for devices
    scanI2C();

    // set DS18B20 power pin HIGH
    pinMode(TEMP_POWER_PIN, OUTPUT);
    digitalWrite(TEMP_POWER_PIN, HIGH);
    Serial.println("✓ DS18B20 power pin (12) set HIGH");

    // set SCD30 power pin HIGH (always on)
    pinMode(SCD30_POWER_PIN, OUTPUT);
    digitalWrite(SCD30_POWER_PIN, HIGH);
    Serial.println("✓ SCD30 power pin (53) set HIGH");

    // initialize light encoder power and ground
    pinMode(LIGHT_ENCODER_POWER_PIN, OUTPUT);
    digitalWrite(LIGHT_ENCODER_POWER_PIN, HIGH);
    pinMode(LIGHT_ENCODER_GND_PIN, OUTPUT);
    digitalWrite(LIGHT_ENCODER_GND_PIN, LOW);
    pinMode(LIGHT_ENCODER_SW_PIN, INPUT_PULLUP);
    pinMode(LIGHT_ENCODER_DT_PIN, INPUT_PULLUP);
    pinMode(LIGHT_ENCODER_CLK_PIN, INPUT_PULLUP);
    lastEncoderClkState = digitalRead(LIGHT_ENCODER_CLK_PIN);
    Serial.println("✓ Light encoder initialized (D40 power, D38 ground)");

    // initialize time encoder power and ground
    pinMode(TIME_ENCODER_POWER_PIN, OUTPUT);
    digitalWrite(TIME_ENCODER_POWER_PIN, HIGH);
    pinMode(TIME_ENCODER_GND_PIN, OUTPUT);
    digitalWrite(TIME_ENCODER_GND_PIN, LOW);
    pinMode(TIME_ENCODER_BUTTON_PIN, INPUT_PULLUP);
    pinMode(TIME_ENCODER_DT_PIN, INPUT_PULLUP);
    pinMode(TIME_ENCODER_CLK_PIN, INPUT_PULLUP);
    lastTimeEncoderClkState = digitalRead(TIME_ENCODER_CLK_PIN);
    Serial.println("✓ Time encoder initialized (D37 power, D35 ground)");

    // initialize SPI display
    pinMode(TFT_BL, OUTPUT);
    digitalWrite(TFT_BL, HIGH);
    SPI.begin();
    tft.init(240, 320);
    tft.setRotation(1);
    tft.fillScreen(BLACK);
    Serial.println("✓ TFT display initialized");

    // initialize DS18B20 sensor
    sensor1.begin();
    Serial.print("✓ Found ");
    Serial.print(sensor1.getDeviceCount());
    Serial.println(" device(s) on sensor bus");

    // link to the control unit; using Serial3 (TX=14, RX=15) on a Mega.
    // Serial1 (18/19) is freed for the time encoder CLK.
    Serial3.begin(9600);
    Serial.println("✓ Serial3 initialized (9600 baud)");

    // initialize SCD30 sensor
    g_scd30Ready = false;
    if (!scd30.begin()) {
        Serial.println("✗ Failed to find SCD30 chip");
    } else {
        Serial.println("✓ SCD30 initialized");
        
        // give sensor time to initialize
        delay(500);
        
        // ensure continuous measurement is started
        if (!scd30.startContinuousMeasurement(0)) {
            Serial.println("✗ Failed to start SCD30 measurements");
        } else {
            Serial.println("✓ SCD30 measurements started");
            g_scd30Ready = true;
        }
        
        // give sensor time to transition to measurement mode
        delay(500);
        
        // set measurement interval to 2 seconds (minimum recommended is 2 seconds)
        if (g_scd30Ready && !scd30.setMeasurementInterval(2)) {
            Serial.println("⚠ Failed to set measurement interval (sensor may use default)");
        } else if (g_scd30Ready) {
            Serial.println("✓ Measurement interval set to 2 seconds");
        }
        
        if (g_scd30Ready) {
            Serial.print("Current measurement interval: ");
            Serial.print(scd30.getMeasurementInterval());
            Serial.println(" seconds");
        }
    }

    Serial.println("=== Ready ===\n");
    delay(500);

    s_forceFullTempRedraw = true;
    s_tempLayoutReady = false;
    s_forceCornerRedraw = true;
    for (uint8_t i = 0; i < kTempSlots; i++) {
        s_prevTempChars[i] = '\0';
    }
    s_prevTempChars[kTempSlots] = '\0';
}

void loop()
{
    unsigned long now = millis();

    processLightEncoder(now);
    processTimeEncoder(now);
    updateTimer(now);

    if (now - lastUpdate >= UPDATE_INTERVAL)
    {
        lastUpdate = now;

        float tempC = readDSTemperature(sensor1);

        // track consecutive bad temp reads
        if (tempC == -127.0) {
            consecutiveBadTemp++;
        } else {
            consecutiveBadTemp = 0;
        }

        float setpointC = (float)temperatureSetpoint;

        // read SCD30 data (never call if init failed — can wedge I2C / reset MCU)
        if (g_scd30Ready && scd30.dataReady()) {
            if (scd30.read()) {
                lastCO2 = scd30.CO2;
                lastHumidity = scd30.relative_humidity;
                consecutiveBadCO2 = 0;
                consecutiveBadHumidity = 0;
            } else {
                consecutiveBadCO2++;
                consecutiveBadHumidity++;
            }
        }

        // check for emergency conditions
        bool emergency = (tempC > 110.0) || (tempC == -127.0);

        uint8_t priority = 0;
        if (!emergency) {
            priority = computePriority(tempC, setpointC);
            sendHeaterMessage(priority);
        } else {
            // emergency: send shutdown command (priority 0)
            sendHeaterMessage(0);
        }

        if (timerExpired && !timerExpireSent) {
            sendTimerExpiryMessages();
        }

        maybeSendLightMessage();

        // Full display update (handles tempDisplay vs lightDisplay switching).
        updateDisplay(tempC, setpointC, priority, emergency, lastCO2, lastHumidity);

        // log every 5 seconds in single line
        if (now - lastLog >= LOG_INTERVAL) {
            lastLog = now;
            
            Serial.print("[");
            Serial.print(now / 1000);
            Serial.print("s] ");
            
            // Temp (show "-" if 2+ bad reads)
            if (consecutiveBadTemp >= 2) {
                Serial.print("T=- ");
            } else {
                Serial.print("T=");
                Serial.print(tempC, 1);
                Serial.print("C ");
            }
            
            // CO2 (show "-" if 2+ bad reads)
            if (consecutiveBadCO2 >= 2) {
                Serial.print("CO2=- ");
            } else {
                Serial.print("CO2=");
                Serial.print(lastCO2, 0);
                Serial.print("ppm ");
            }
            
            // Humidity (show "-" if 2+ bad reads)
            if (consecutiveBadHumidity >= 2) {
                Serial.print("Hum=- ");
            } else {
                Serial.print("Hum=");
                Serial.print(lastHumidity, 1);
                Serial.print("% ");
            }
            
            // Setpoint
            Serial.print("Set=");
            Serial.print(temperatureSetpoint, 1);
            Serial.print("C ");
            
            // Time remaining
            if (timerActive && !timerExpired) {
                Serial.print("Time=");
                Serial.print(timerRemainingMs / 60000.0, 1);
                Serial.print("min ");
            } else {
                Serial.print("Time=0.0min ");
            }
            
            // Indoor light intensity
            Serial.print("InLight=");
            Serial.print(insideLightLevel);
            Serial.print("% ");
            
            // Outdoor light intensity
            Serial.print("OutLight=");
            Serial.print(outsideLightLevel);
            Serial.println("%");
        }
    }

    // Fast tick (10 Hz) that only repaints the corner labels — this is where
    // the timer flash and dial-driven values (timer/setpoint) live. The big
    // temp digits and full-screen mode switching stay on the 1 Hz tick above
    // so we don't saturate the Mega's slow SPI bus.
    static unsigned long lastFastTick = 0;
    if (now - lastFastTick >= 100UL) {
        lastFastTick = now;
        bool inLightAdjustmentMode = (lastLightAdjustmentTime != 0) &&
            ((now - lastLightAdjustmentTime) < LIGHT_ADJUSTMENT_DISPLAY_DURATION);
        // Only paint corners when the temp screen is showing (not the light overlay).
        if (!inLightAdjustmentMode) {
            drawCornerLabels((float)temperatureSetpoint, lastCO2, lastHumidity);
        }
    }

    // allow the CPU to perform background tasks;
    // do not block with long delays so updates remain regular.
}
