#include "DimmerLightService.h"

DimmerLightService::DimmerLightService(uint8_t triacPin, uint8_t zeroCrossPin)
    : _dimmer(triacPin, zeroCrossPin),
      _currentIntensity(0),
      _targetIntensity(0),
      _lastUpdateTime(millis())
{
}

void DimmerLightService::begin()
{
    _dimmer.begin();
    _dimmer.setEnabled(true);
    _lastUpdateTime = millis();
}

void DimmerLightService::setIntensity(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    _targetIntensity = percent;
}

uint8_t DimmerLightService::getCurrentIntensity() const
{
    return _currentIntensity;
}

uint8_t DimmerLightService::getTargetIntensity() const
{
    return _targetIntensity;
}

void DimmerLightService::update()
{
    // Update the dimmer hardware
    _dimmer.update();
    
    // Handle smooth brightness transitions
    unsigned long now = millis();
    unsigned long elapsed = now - _lastUpdateTime;
    _lastUpdateTime = now;

    // If we're already at target, no need to transition
    if (_currentIntensity == _targetIntensity) {
        return;
    }

    int16_t increment = getIncrementForTransition(elapsed);

    if (_currentIntensity < _targetIntensity) {
        _currentIntensity += increment;
        if (_currentIntensity >= _targetIntensity) {
            _currentIntensity = _targetIntensity;
        }
    } else {
        _currentIntensity -= increment;
        if (_currentIntensity <= _targetIntensity) {
            _currentIntensity = _targetIntensity;
        }
    }

    // Set the actual dimmer level
    _dimmer.setDimmingLevel(_currentIntensity);
}

int16_t DimmerLightService::getIncrementForTransition(unsigned long elapsed)
{
    // Calculate how much to change per update cycle
    // (elapsed * 100) / TRANSITION_TIME_MS gives us the percentage change
    return (int16_t)(((long)elapsed * 100) / TRANSITION_TIME_MS);
}
