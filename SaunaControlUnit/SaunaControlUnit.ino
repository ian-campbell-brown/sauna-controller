#include <Arduino.h>
#include <SoftwareSerial.h>
#include <WiFiS3.h>
#include "sauna_app.h"

const char* WIFI_SSID     = "YourSSID";
const char* WIFI_PASSWORD = "YourPassword";

WiFiServer httpServer(80);

// ────────────────────────────────────────────────────────────
// TriacDimmer
// ────────────────────────────────────────────────────────────

class TriacDimmer {
public:
    explicit TriacDimmer(uint8_t triacPin, uint8_t zeroCrossPin)
        : _triacPin(triacPin), _zeroCrossPin(zeroCrossPin),
          _dimmingPercent(0), _enabled(false),
          _zeroCrossDetected(false), _zeroCrossTime(0), _pulseFired(false) {}

    void begin() {
        pinMode(_triacPin, OUTPUT);
        digitalWrite(_triacPin, LOW);
        pinMode(_zeroCrossPin, INPUT_PULLUP);
        if (_instance == nullptr) { _instance  = this; }
        else                      { _instance2 = this; }
        attachInterrupt(digitalPinToInterrupt(_zeroCrossPin), staticZeroCrossISR, RISING);
    }

    void setDimmingLevel(uint8_t percent) { _dimmingPercent = min(percent, (uint8_t)100); }
    uint8_t getDimmingLevel() const       { return _dimmingPercent; }
    void setEnabled(bool enabled) {
        _enabled = enabled;
        if (!enabled) digitalWrite(_triacPin, LOW);
    }

    void update() {
        if (!_enabled) {
            digitalWrite(_triacPin, LOW);
            _zeroCrossDetected = false;
            return;
        }
        // Full on/off bypasses zero-cross — gate HIGH continuously works for
        // both TRIACs (fires every half-cycle) and SSRs.
        if (_dimmingPercent == 100) {
            digitalWrite(_triacPin, HIGH);
            return;
        }
        if (_dimmingPercent == 0) {
            digitalWrite(_triacPin, LOW);
            _zeroCrossDetected = false;
            return;
        }
        // 1–99%: phase-angle control via zero-cross timing.
        if (_zeroCrossDetected && !_pulseFired) {
            unsigned long now = micros();
            uint16_t targetDelay = calculateDelayMicroseconds(_dimmingPercent);
            if ((now - _zeroCrossTime) >= targetDelay) {
                digitalWrite(_triacPin, HIGH);
                _pulseFired = true;
                delayMicroseconds(10);
                digitalWrite(_triacPin, LOW);
            }
        }
        if (_zeroCrossDetected && (micros() - _zeroCrossTime) > 15000) {
            _zeroCrossDetected = false;
        }
    }

private:
    static const uint16_t MAX_DELAY_US = 9900;

    uint8_t  _triacPin, _zeroCrossPin, _dimmingPercent;
    bool     _enabled;
    volatile bool          _zeroCrossDetected, _pulseFired;
    volatile unsigned long _zeroCrossTime;

    uint16_t calculateDelayMicroseconds(uint8_t percent) const {
        if (percent == 0)   return MAX_DELAY_US + 1;
        if (percent == 100) return 0;
        return (uint16_t)(MAX_DELAY_US * (100 - percent) / 100);
    }

    static void staticZeroCrossISR() {
        unsigned long t = micros();
        noInterrupts();
        if (_instance)  { _instance->_zeroCrossDetected  = true; _instance->_zeroCrossTime  = t; _instance->_pulseFired  = false; }
        if (_instance2) { _instance2->_zeroCrossDetected = true; _instance2->_zeroCrossTime = t; _instance2->_pulseFired = false; }
        interrupts();
    }

    static TriacDimmer* _instance;
    static TriacDimmer* _instance2;
};

TriacDimmer* TriacDimmer::_instance  = nullptr;
TriacDimmer* TriacDimmer::_instance2 = nullptr;

// ────────────────────────────────────────────────────────────
// DimmerLightService
// ────────────────────────────────────────────────────────────

class DimmerLightService {
public:
    explicit DimmerLightService(uint8_t triacPin, uint8_t zeroCrossPin)
        : _dimmer(triacPin, zeroCrossPin),
          _currentIntensity(0), _targetIntensity(0),
          _lastUpdateTime(0) {}

    void begin() {
        _dimmer.begin();
        _dimmer.setEnabled(true);
        _lastUpdateTime = millis();
    }

    void setIntensity(uint8_t percent) {
        _targetIntensity = min(percent, (uint8_t)100);
    }

    void update() {
        _dimmer.update();
        unsigned long now     = millis();
        unsigned long elapsed = now - _lastUpdateTime;
        _lastUpdateTime = now;

        if (_currentIntensity == _targetIntensity) return;

        int16_t increment = (int16_t)(((long)elapsed * 100) / 3000);
        if (increment < 1) increment = 1;

        if (_currentIntensity < _targetIntensity) {
            _currentIntensity = (uint8_t)min((int)_currentIntensity + increment, (int)_targetIntensity);
        } else {
            _currentIntensity = (uint8_t)max((int)_currentIntensity - increment, (int)_targetIntensity);
        }
        _dimmer.setDimmingLevel(_currentIntensity);
    }

private:
    TriacDimmer _dimmer;
    uint8_t     _currentIntensity, _targetIntensity;
    unsigned long _lastUpdateTime;
};

// ────────────────────────────────────────────────────────────
// HeaterService
// ────────────────────────────────────────────────────────────

enum class CircuitState : uint8_t {
    None      = 0,
    Precharge = 1 << 0,
    Main      = 1 << 1,
};

constexpr CircuitState operator|(CircuitState a, CircuitState b) {
    return static_cast<CircuitState>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}
constexpr CircuitState operator&(CircuitState a, CircuitState b) {
    return static_cast<CircuitState>(static_cast<uint8_t>(a) & static_cast<uint8_t>(b));
}

inline bool isMainOn(CircuitState s)      { return (static_cast<uint8_t>(s) & static_cast<uint8_t>(CircuitState::Main))      != 0; }
inline bool isPrechargeOn(CircuitState s) { return (static_cast<uint8_t>(s) & static_cast<uint8_t>(CircuitState::Precharge)) != 0; }

constexpr CircuitState OFF_FULL              = CircuitState::None;
constexpr CircuitState OFF_MAIN_ON_PRECHARGE = CircuitState::Precharge;
constexpr CircuitState ON_MAIN_AND_PRECHARGE = CircuitState::Precharge | CircuitState::Main;
constexpr CircuitState ON_MAIN               = CircuitState::Main;

struct TargetState { CircuitState state; uint8_t priority; };

class HeaterService {
public:
    explicit HeaterService(int pin, int prechargePin1, int prechargePin2, int overridePin = -1)
        : _pin(pin), _prechargePin1(prechargePin1), _prechargePin2(prechargePin2),
          _overridePin(overridePin), _lastMessageTime(millis()),
          _lastMainTransitionTime(0), _prechargeStartTime(0),
          _currentState(OFF_FULL), _nextTarget({ OFF_FULL, 255 })
    {
        pinMode(_pin, OUTPUT);           digitalWrite(_pin, LOW);
        pinMode(_prechargePin1, OUTPUT); digitalWrite(_prechargePin1, LOW);
        pinMode(_prechargePin2, OUTPUT); digitalWrite(_prechargePin2, LOW);
        if (_overridePin >= 0) pinMode(_overridePin, INPUT_PULLUP);
    }

    void setTargetValue(uint8_t value) {
        _lastMessageTime = millis();
        if (value < 128) {
            _nextTarget = { OFF_FULL, (uint8_t)map(value, 128, 0, 0, 100) };
        } else {
            _nextTarget = { ON_MAIN,  (uint8_t)map(value, 128, 254, 0, 100) };
        }
    }

    void update() {
        unsigned long now = millis();
        if (isOverrideActive() && (now - _lastMessageTime) > NO_MESSAGE_TIMEOUT_MS) {
            _nextTarget = { ON_MAIN, 255 };
            _lastMessageTime = now;
        }
        if (shouldEmergencyStop()) {
            transitionToTarget(OFF_FULL);
            return;
        }
        transitionToTarget(determineCircuitChange());
    }

private:
    static const unsigned long MAX_INTERVAL_MS      = 900000UL;
    static const unsigned long NO_MESSAGE_TIMEOUT_MS = 30000UL;
    static const unsigned long PRECHARGE_LEAD_ON_MS  = 1000UL;
    static const unsigned long PRECHARGE_POST_ON_MS  = 1000UL;

    int _pin, _prechargePin1, _prechargePin2, _overridePin;
    unsigned long _lastMessageTime, _lastMainTransitionTime, _prechargeStartTime;
    CircuitState _currentState;
    TargetState  _nextTarget;

    bool isOverrideActive() const { return _overridePin >= 0 && digitalRead(_overridePin) == LOW; }

    bool shouldEmergencyStop() {
        return !isOverrideActive() && (millis() - _lastMessageTime) > NO_MESSAGE_TIMEOUT_MS;
    }

    bool hasSequencePrechargeCompleted()  { return millis() - _prechargeStartTime      >= PRECHARGE_LEAD_ON_MS; }
    bool hasSequencePostchargeCompleted() { return _lastMainTransitionTime != 0 && (millis() - _lastMainTransitionTime) >= PRECHARGE_POST_ON_MS; }
    bool hasMainTransitionCoolDownCompleted() {
        if (_lastMainTransitionTime == 0) return true; // never transitioned — allow immediately
        unsigned long minDur = MAX_INTERVAL_MS * (100UL - _nextTarget.priority) / 100UL;
        return (millis() - _lastMainTransitionTime) >= minDur;
    }

    CircuitState determineCircuitChange() {
        unsigned long now         = millis();
        bool desiredMain          = isMainOn(_nextTarget.state);
        bool currentMain          = isMainOn(_currentState);
        bool currentPrecharge     = isPrechargeOn(_currentState);

        if (desiredMain != currentMain) {
            if (!hasMainTransitionCoolDownCompleted()) return _currentState;
            if (desiredMain) {
                if (!currentPrecharge) { _prechargeStartTime = now; return OFF_MAIN_ON_PRECHARGE; }
                else if (hasSequencePrechargeCompleted()) return ON_MAIN_AND_PRECHARGE;
            } else {
                if (!currentPrecharge) { _prechargeStartTime = now; return ON_MAIN_AND_PRECHARGE; }
                else if (now - _prechargeStartTime >= PRECHARGE_POST_ON_MS) return OFF_MAIN_ON_PRECHARGE;
            }
        } else if (currentPrecharge && hasSequencePostchargeCompleted()) {
            return currentMain ? ON_MAIN : OFF_FULL;
        }
        return _currentState;
    }

    void transitionToTarget(CircuitState state) {
        int prechargeVal = isPrechargeOn(state) ? HIGH : LOW;
        digitalWrite(_prechargePin1, prechargeVal);
        digitalWrite(_prechargePin2, prechargeVal);
        int mainVal    = isMainOn(state) ? HIGH : LOW;
        int currentVal = digitalRead(_pin);
        digitalWrite(_pin, mainVal);
        if (currentVal != mainVal) _lastMainTransitionTime = millis();
        _currentState = state;
    }
};

// ────────────────────────────────────────────────────────────
// Sauna status (populated by incoming STATUS_MESSAGE packets)
// ────────────────────────────────────────────────────────────

struct SaunaStatus {
    uint8_t       state;       // 0=off, 1=delay, 2=on
    int           tempC;
    int           setpointC;
    unsigned long secs;
    unsigned long receivedAt;
};
static SaunaStatus g_status = {0, 0, 0, 0, 0};

// ────────────────────────────────────────────────────────────
// MessageReader
// ────────────────────────────────────────────────────────────

const char INSIDE_LIGHT_MESSAGE  = 'I';
const char OUTSIDE_LIGHT_MESSAGE = 'O';
const char HEATER_MESSAGE        = 'H';
const char TIMER_MESSAGE         = 'T';
const char STATUS_MESSAGE        = 'S';
const char MESSAGE_SEPERATOR     = '|';
const uint8_t MESSAGE_LENGTH     = 3;

class MessageReader {
public:
    MessageReader(Stream& io, HeaterService& heaterService,
                  DimmerLightService& insideService, DimmerLightService& outsideService)
        : _io(io), _lastCharTime(0), _lastMessageTime(0),
          _heaterService(heaterService),
          _insideService(insideService), _outsideService(outsideService)
    {
        _currentMessage = "";
    }

    void readNextMessage() {
        if (_io.available() > 0) {
            char c = _io.read();
            _lastCharTime = millis();

            if (c == MESSAGE_SEPERATOR) {
                processMessage();
                _currentMessage = "";
            } else {
                _currentMessage += c;
            }
        } else if (_currentMessage.length() > 0) {
            if (millis() - _lastCharTime > 500) {
                _currentMessage = "";
            }
        }
    }

private:
    Stream&            _io;
    char               _lastReceivedChar;
    unsigned long      _lastCharTime, _lastMessageTime;
    String             _currentMessage;
    HeaterService&     _heaterService;
    DimmerLightService& _insideService;
    DimmerLightService& _outsideService;

    void processMessage() {
        if (_currentMessage.length() < MESSAGE_LENGTH) {
            _currentMessage = "";
            return;
        }
        char   type    = _currentMessage.charAt(0);
        String payload = _currentMessage.substring(1);
        int    base    = (type == HEATER_MESSAGE) ? 16 : 10;
        int    value   = (int)strtol(payload.c_str(), nullptr, base);

        _lastMessageTime = millis();

        switch (type) {
            case INSIDE_LIGHT_MESSAGE:  _insideService.setIntensity(value);   break;
            case OUTSIDE_LIGHT_MESSAGE: _outsideService.setIntensity(value);  break;
            case HEATER_MESSAGE:        _heaterService.setTargetValue(value); break;
            case STATUS_MESSAGE:
                if (payload.length() >= 12) {
                    g_status.state      = (uint8_t)(payload.charAt(0) - '0');
                    g_status.tempC      = (int)strtol(payload.substring(1, 4).c_str(), nullptr, 10);
                    g_status.setpointC  = (int)strtol(payload.substring(4, 7).c_str(), nullptr, 10);
                    g_status.secs       = (unsigned long)strtol(payload.substring(7, 12).c_str(), nullptr, 10);
                    g_status.receivedAt = millis();
                }
                break;
            default: break;
        }
    }
};

// ────────────────────────────────────────────────────────────
// Pin assignments
// ────────────────────────────────────────────────────────────

const int INSIDE_LIGHT_PIN      = 5;
const int OUTSIDE_LIGHT_PIN     = 3;
const int HEATER_PIN            = 13;
const int HEATER_PRECHARGE_PIN1 = 11;
const int HEATER_PRECHARGE_PIN2 = 12;
const int HEATER_OVERRIDE_PIN   = 7;
const int LINK_RX_PIN           = 8;
const int LINK_TX_PIN           = 9;

SoftwareSerial     link(LINK_RX_PIN, LINK_TX_PIN);
DimmerLightService insideService(INSIDE_LIGHT_PIN, 2);
DimmerLightService outsideService(OUTSIDE_LIGHT_PIN, 2);
HeaterService      heaterService(HEATER_PIN, HEATER_PRECHARGE_PIN1, HEATER_PRECHARGE_PIN2, HEATER_OVERRIDE_PIN);
MessageReader      reader(link, heaterService, insideService, outsideService);

// ────────────────────────────────────────────────────────────
// WiFi HTTP helpers
// ────────────────────────────────────────────────────────────

void sendTimerMessage(int minutes) {
    char buf[7];
    snprintf(buf, sizeof(buf), "%c%03d%c", TIMER_MESSAGE, minutes, MESSAGE_SEPERATOR);
    link.print(buf);
}

String buildStatusJson() {
    bool fresh = g_status.receivedAt > 0 && (millis() - g_status.receivedAt < 15000);
    const char* stateStr = (g_status.state == 2) ? "on"
                         : (g_status.state == 1) ? "delay" : "off";
    String j = "{\"state\":\"";
    j += fresh ? stateStr : "unknown";
    j += "\",\"tempC\":";    j += g_status.tempC;
    j += ",\"setpointC\":";  j += g_status.setpointC;
    j += ",\"secs\":";       j += g_status.secs;
    j += "}";
    return j;
}

void handleHttp() {
    if (WiFi.status() != WL_CONNECTED) return;
    WiFiClient client = httpServer.available();
    if (!client) return;

    String reqLine = "";
    unsigned long t0 = millis();
    while (client.connected() && millis() - t0 < 500) {
        if (client.available()) {
            char c = client.read();
            if (c == '\n') break;
            if (c != '\r') reqLine += c;
        }
    }
    while (client.available()) client.read();  // drain remaining headers

    if (reqLine.startsWith("GET / ")) {
        client.print("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n");
        client.print(INDEX_HTML);
    } else if (reqLine.startsWith("GET /manifest.json")) {
        client.print("HTTP/1.1 200 OK\r\nContent-Type: application/manifest+json\r\nConnection: close\r\n\r\n");
        client.print(MANIFEST_JSON);
    } else if (reqLine.startsWith("POST /timer")) {
        int q = reqLine.indexOf("minutes=");
        int minutes = (q >= 0) ? constrain(reqLine.substring(q + 8).toInt(), 0, 180) : 0;
        sendTimerMessage(minutes);
        client.print("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\nOK");
    } else if (reqLine.startsWith("GET /status")) {
        String body = buildStatusJson();
        client.print("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n\r\n");
        client.print(body);
    } else {
        client.print("HTTP/1.1 404 Not Found\r\n\r\n");
    }
    client.stop();
}

// ────────────────────────────────────────────────────────────
// Main
// ────────────────────────────────────────────────────────────

void setup() {
    insideService.begin();
    outsideService.begin();
    link.begin(9600);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    httpServer.begin();
}

void loop() {
    reader.readNextMessage();
    insideService.update();
    outsideService.update();
    heaterService.update();
    handleHttp();
}
