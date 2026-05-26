#include "HeaterService.h"

HeaterService::HeaterService(int pin, int prechargePin1, int prechargePin2, int overridePin)
    : _pin(pin),
      _prechargePin1(prechargePin1),
      _prechargePin2(prechargePin2),
      _overridePin(overridePin),
      _lastMessageTime(millis()),
      _prechargeStartTime(0),
      _currentState(OFF_FULL),
      _nextTarget(IMMEDIATE_OFF_TARGET)
{
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, LOW);
    pinMode(_prechargePin1, OUTPUT);
    digitalWrite(_prechargePin1, LOW);
    pinMode(_prechargePin2, OUTPUT);
    digitalWrite(_prechargePin2, LOW);

    if (_overridePin >= 0) {
        // Use internal pull-up; active when pulled LOW.
        pinMode(_overridePin, INPUT_PULLUP);
    }
}

static const char* stateToString(CircuitState s)
{
    if (s == OFF_FULL) return "OFF_FULL";
    if (s == OFF_MAIN_ON_PRECHARGE) return "OFF_MAIN_ON_PRECHARGE";
    if (s == ON_MAIN_AND_PRECHARGE) return "ON_MAIN_AND_PRECHARGE";
    if (s == ON_MAIN) return "ON_MAIN";
    return "UNKNOWN";
}

void HeaterService::setTargetValue(uint8_t value)
{
    _lastMessageTime = millis();

    if (value < INTERVAL_VALUE_MID)
    {
        unsigned long priority = map(value, INTERVAL_VALUE_MID, INTERVAL_VALUE_LOW, 0, 100);
        _nextTarget = { OFF_FULL, priority };
    }
    else
    {
        unsigned long priority = map(value, INTERVAL_VALUE_MID, INTERVAL_VALUE_HIGH, 0, 100);
        _nextTarget = { ON_MAIN, priority };
    }

    Serial.print("HeaterService: setTargetValue(" );
    Serial.print(value);
    Serial.print(") -> ");
    Serial.print(stateToString(_nextTarget.state));
    Serial.print(" (priority=");
    Serial.print(_nextTarget.priority);
    Serial.println(")");
}

CircuitState HeaterService::determineCircuitChange()
{
    unsigned long now = millis();
    bool desiredMain = isMainOn(_nextTarget.state);
    bool currentMain = isMainOn(_currentState);
    bool currentPrecharge = isPrechargeOn(_currentState);

    if (desiredMain != currentMain && hasMainTransitionCoolDownCompleted())
    {
        if (desiredMain)
        {
            if (!currentPrecharge)
            {
                _prechargeStartTime = now;
                return OFF_MAIN_ON_PRECHARGE;
            }
            else if (hasSequencePrechargeCompleted())
            {
                return ON_MAIN_AND_PRECHARGE;
            }
        } 
        else if (!currentPrecharge)
        {
            _prechargeStartTime = now;
            return ON_MAIN_AND_PRECHARGE;
        }
        else if (now - _prechargeStartTime >= PRECHARGE_POST_ON_MS)
        {
            return OFF_MAIN_ON_PRECHARGE;
        }
    }
    else if (currentPrecharge && hasSequencePostchargeCompleted())
    {
        return currentMain ? ON_MAIN : OFF_FULL;
    }

    return _currentState;
}

bool HeaterService::hasSequencePostchargeCompleted()
{
    return millis() - _lastMainTransitionTime >= PRECHARGE_POST_ON_MS;
}

bool HeaterService::hasSequencePrechargeCompleted()
{
    return millis() - _prechargeStartTime >= PRECHARGE_LEAD_ON_MS;
}

bool HeaterService::hasMainTransitionCoolDownCompleted()
{
    return millis() - _lastMainTransitionTime >= calculateMainTransistionDelay(_nextTarget.priority);
}

void HeaterService::update()
{
    unsigned long now = millis();
    bool overrideActive = isOverrideActive();

    Serial.print("HeaterService.update: current=");
    Serial.print(stateToString(_currentState));
    Serial.print(" next=");
    Serial.print(stateToString(_nextTarget.state));
    Serial.print(" override=");
    Serial.print(overrideActive ? "ON" : "OFF");
    Serial.print(" lastMsgAge=");
    Serial.print(now - _lastMessageTime);
    Serial.println();

    // Override pin keeps the heater on when no new messages are received.
    if (overrideActive && (now - _lastMessageTime) > NO_MESSAGE_TIMEOUT_MS)
    {
        Serial.println("HeaterService: override active, forcing heater ON");
        _nextTarget = { ON_MAIN, UINT8_MAX };
        _lastMessageTime = now;
    }

    if (shouldEmergencyStop())
    {
        Serial.println("HeaterService: no message timeout, emergency off");
        transitionToTarget(OFF_FULL);
        return;
    } 
    else if (isOverrideActive() && _lastMessageTime - millis() > NO_MESSAGE_TIMEOUT_MS)
    {
        transitionToTarget(ON_MAIN);
        return;
    }

    CircuitState immediateTarget = determineCircuitChange();
    Serial.print("HeaterService: determined target -> ");
    Serial.println(stateToString(immediateTarget));
    transitionToTarget(immediateTarget);
}

bool HeaterService::shouldEmergencyStop()
{
    if (isOverrideActive())
    {
        return false;
    }

    return (millis() - _lastMessageTime) > NO_MESSAGE_TIMEOUT_MS;
}

bool HeaterService::isOverrideActive() const
{
    return _overridePin >= 0 && digitalRead(_overridePin) == LOW;
}

unsigned long HeaterService::calculateMainTransistionDelay(unsigned long priority)
{
    unsigned long minDuration = MAX_INTERVAL_MS - (priority / 100UL);

    unsigned long transistionDelay;
    if (millis() - _lastMainTransitionTime < minDuration)
    {
        transistionDelay =  millis() - _lastMainTransitionTime + minDuration;
    }
    else
    {
        transistionDelay = 0;
    }

    return transistionDelay;
}

void HeaterService::transitionToTarget(CircuitState state)
{
    int prechargeValue = isPrechargeOn(state) ? HIGH : LOW;
    digitalWrite(_prechargePin1, prechargeValue);
    digitalWrite(_prechargePin2, prechargeValue);

    int mainValue = isMainOn(state) ? HIGH : LOW;
    int currentValue = digitalRead(_pin);
    digitalWrite(_pin, mainValue);

    if (currentValue != mainValue)
    {
        _lastMainTransitionTime = millis();
    }

    _currentState = state;
}