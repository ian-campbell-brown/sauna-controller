#ifndef HEATER_SERVICE_H
#define HEATER_SERVICE_H

#include "Arduino.h"

enum class CircuitState : uint8_t {
    None       = 0,
    Precharge  = 1 << 0,
    Main       = 1 << 1,
};

constexpr CircuitState operator|(CircuitState a, CircuitState b) noexcept {
    return static_cast<CircuitState>(
        static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}
constexpr CircuitState operator&(CircuitState a, CircuitState b) noexcept {
    return static_cast<CircuitState>(
        static_cast<uint8_t>(a) & static_cast<uint8_t>(b));
}
constexpr CircuitState& operator|=(CircuitState& a, CircuitState b) noexcept {
    a = a | b;
    return a;
}


inline bool isMainOn(CircuitState s) {
    return (static_cast<uint8_t>(s) & static_cast<uint8_t>(CircuitState::Main)) != 0;
}
inline bool isPrechargeOn(CircuitState s) {
    return (static_cast<uint8_t>(s) & static_cast<uint8_t>(CircuitState::Precharge)) != 0;
}

constexpr CircuitState OFF_FULL = CircuitState::None;
constexpr CircuitState OFF_MAIN_ON_PRECHARGE = CircuitState::Precharge;
constexpr CircuitState ON_MAIN_AND_PRECHARGE = CircuitState::Precharge | CircuitState::Main;
constexpr CircuitState ON_MAIN = CircuitState::Main;

struct TargetState
{
    CircuitState state;
    uint8_t priority;
};

const TargetState IMMEDIATE_OFF_TARGET = { OFF_FULL, UINT8_MAX };

class HeaterService {
public:
    explicit HeaterService(int pin, int prechargePin1, int prechargePin2, int overridePin = -1);
    void setTargetValue(uint8_t value);
    void update();

private:
    const unsigned long MAX_INTERVAL_MS = 900000;
    const unsigned long NO_MESSAGE_TIMEOUT_MS = 15000; 
    const unsigned long PRECHARGE_LEAD_ON_MS = 1000;
    const unsigned long PRECHARGE_POST_ON_MS = 1000;

    static const uint8_t INTERVAL_VALUE_LOW = 0;
    static const uint8_t INTERVAL_VALUE_MID = 128;
    static const uint8_t INTERVAL_VALUE_HIGH = 254;

    void transitionToTarget(CircuitState state);
    unsigned long calculateMainTransistionDelay(unsigned long priority);
    CircuitState determineCircuitChange();
    bool hasSequencePostchargeCompleted();
    bool hasSequencePrechargeCompleted();
    bool hasMainTransitionCoolDownCompleted();
    bool shouldEmergencyStop();
    bool isOverrideActive() const;

    TargetState _nextTarget;
    CircuitState _currentState;

    unsigned long _prechargeStartTime;

    int _pin;
    int _prechargePin1;
    int _prechargePin2;
    int _overridePin;
    unsigned long _lastMessageTime;
    unsigned long _lastMainTransitionTime;
};

#endif
