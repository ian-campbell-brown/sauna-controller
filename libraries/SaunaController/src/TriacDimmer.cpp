#include "TriacDimmer.h"

// Static instance pointer for ISR
TriacDimmer* TriacDimmer::_instance = nullptr;

TriacDimmer::TriacDimmer(uint8_t triacPin, uint8_t zeroCrossPin)
    : _triacPin(triacPin),
      _zeroCrossPin(zeroCrossPin),
      _dimmingPercent(0),
      _enabled(false),
      _zeroCrossDetected(false),
      _zeroCrossTime(0),
      _pulseFired(false)
{
}

void TriacDimmer::begin()
{
    // Setup TRIAC gate pin as output
    pinMode(_triacPin, OUTPUT);
    digitalWrite(_triacPin, LOW);
    
    // Setup zero-cross input pin
    pinMode(_zeroCrossPin, INPUT);
    
    // Store instance pointer for ISR
    _instance = this;
    
    // Attach external interrupt for zero-cross detection
    // RISING edge: when the zero-cross detector output goes HIGH
    attachInterrupt(digitalPinToInterrupt(_zeroCrossPin), 
                    staticZeroCrossISR, RISING);
}

void TriacDimmer::setDimmingLevel(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    _dimmingPercent = percent;
}

uint8_t TriacDimmer::getDimmingLevel() const
{
    return _dimmingPercent;
}

void TriacDimmer::setEnabled(bool enabled)
{
    _enabled = enabled;
    if (!enabled) {
        // Disable TRIAC immediately
        digitalWrite(_triacPin, LOW);
    }
}

bool TriacDimmer::isEnabled() const
{
    return _enabled;
}

bool TriacDimmer::hasZeroCross() const
{
    return _zeroCrossDetected;
}

uint16_t TriacDimmer::calculateDelayMicroseconds(uint8_t percent) const
{
    // If 0%, delay the entire half-cycle (never fire)
    if (percent == 0) {
        return MAX_DELAY_US + 1; // Beyond max delay
    }
    
    // If 100%, fire immediately after zero-cross
    if (percent == 100) {
        return 0;
    }
    
    // Linear mapping: 1-99% maps to MAX_DELAY_US down to ~100us
    // Formula: delay = MAX_DELAY_US * (100 - percent) / 100
    // This ensures that higher percentage = earlier fire = more power
    return (uint16_t)(MAX_DELAY_US * (100 - percent) / 100);
}

void TriacDimmer::staticZeroCrossISR()
{
    if (_instance != nullptr) {
        // Record the zero-cross event and timestamp
        noInterrupts();
        _instance->_zeroCrossDetected = true;
        _instance->_zeroCrossTime = micros();
        _instance->_pulseFired = false;  // Reset pulse flag for this cycle
        interrupts();
    }
}

void TriacDimmer::update()
{
    // If dimmer is disabled, ensure TRIAC is off
    if (!_enabled) {
        digitalWrite(_triacPin, LOW);
        _zeroCrossDetected = false;
        return;
    }
    
    // Check if we've detected a zero-cross
    if (_zeroCrossDetected && !_pulseFired) {
        unsigned long now = micros();
        unsigned long elapsedMicros = now - _zeroCrossTime;
        
        // Calculate the delay we need to wait before firing
        uint16_t targetDelay = calculateDelayMicroseconds(_dimmingPercent);
        
        // When we've reached the target delay, fire the TRIAC pulse
        if (elapsedMicros >= targetDelay) {
            // Fire TRIAC gate
            digitalWrite(_triacPin, HIGH);
            
            // Mark that we've fired this cycle
            _pulseFired = true;
            
            // The pulse width is maintained by hardware (typical TRIAC holds with minimal gate current)
            // Schedule the pulse off time
            delayMicroseconds(PULSE_WIDTH_US);
            digitalWrite(_triacPin, LOW);
        }
    }
    
    // Clear zero-cross flag after a full half-cycle period
    // (Approximately 10ms at 50Hz, 8.3ms at 60Hz)
    // We'll use a timeout of 15ms to be safe
    if (_zeroCrossDetected) {
        unsigned long now = micros();
        if ((now - _zeroCrossTime) > 15000) {  // 15ms in microseconds
            _zeroCrossDetected = false;
        }
    }
}
