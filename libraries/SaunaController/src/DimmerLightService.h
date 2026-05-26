#ifndef DIMMER_LIGHT_SERVICE_H
#define DIMMER_LIGHT_SERVICE_H

#include "Arduino.h"
#include "TriacDimmer.h"

/**
 * InsideLightService - Manages AC light dimming with smooth transitions
 * 
 * Uses the TriacDimmer controller to manage zero-cross detection and TRIAC firing.
 * Provides smooth brightness transitions over a configurable time period.
 */
class DimmerLightService {
public:
    /**
     * Constructor
     * @param triacPin Pin connected to TRIAC gate drive circuit
     * @param zeroCrossPin Pin receiving zero-cross detector signal (D2 recommended)
     */
    explicit DimmerLightService(uint8_t triacPin, uint8_t zeroCrossPin);
    
    /**
     * Initialize the dimmer service
     * Must be called once during setup
     */
    void begin();
    
    /**
     * Set target light intensity (0-100%)
     * The light will smoothly transition to this value
     */
    void setIntensity(uint8_t percent);
    
    /**
     * Get current light intensity (0-100%)
     */
    uint8_t getCurrentIntensity() const;
    
    /**
     * Get target light intensity (0-100%)
     */
    uint8_t getTargetIntensity() const;
    
    /**
     * Update the dimmer service
     * Must be called frequently from the main loop (ideally on every iteration)
     */
    void update();

private:
    static const uint16_t TRANSITION_TIME_MS = 3000;  // 3 second transition

    int16_t getIncrementForTransition(unsigned long elapsed);

    TriacDimmer _dimmer;
    uint8_t _currentIntensity;
    uint8_t _targetIntensity;
    unsigned long _lastUpdateTime;
};

#endif // INSIDE_LIGHT_SERVICE_H
