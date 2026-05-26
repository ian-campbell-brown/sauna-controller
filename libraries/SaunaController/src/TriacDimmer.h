#ifndef TRIAC_DIMMER_H
#define TRIAC_DIMMER_H

#include "Arduino.h"

/**
 * TriacDimmer - Custom TRIAC dimmer controller for Uno R4 (RA4M1)
 * 
 * Handles AC dimming using zero-cross detection and TRIAC gate control.
 * Optimized for the Renesas RA4M1 processor on Arduino Uno R4 WiFi.
 * 
 * Hardware Setup:
 * - zeroCrossPin: Input from zero-cross detector (D2 recommended)
 * - triacPin: Output to TRIAC gate drive circuit (D3 recommended)
 * 
 * The zero-cross detector should output a pulse (40-100ms) each time
 * the AC mains voltage crosses zero. This typically runs at 50Hz (20ms)
 * or 60Hz (16.67ms) depending on your region.
 */
class TriacDimmer {
public:
    /**
     * Constructor
     * @param triacPin Pin connected to TRIAC gate drive
     * @param zeroCrossPin Pin receiving zero-cross detector signal
     */
    explicit TriacDimmer(uint8_t triacPin, uint8_t zeroCrossPin);
    
    /**
     * Initialize the dimmer
     * Must be called once during setup
     */
    void begin();
    
    /**
     * Set dimming level (0-100%)
     * 0 = off, 100 = full brightness
     */
    void setDimmingLevel(uint8_t percent);
    
    /**
     * Get current dimming level
     * @return Current dimming level (0-100)
     */
    uint8_t getDimmingLevel() const;
    
    /**
     * Enable/disable the dimmer
     */
    void setEnabled(bool enabled);
    
    /**
     * Check if dimmer is enabled
     */
    bool isEnabled() const;
    
    /**
     * CRITICAL: Must be called frequently from loop()
     * Controls TRIAC gate pulse timing based on zero-cross signal
     * Call at least 10,000 times per second for accurate dimming
     */
    void update();
    
    /**
     * Check if a zero-cross has been detected
     * Used internally for synchronization
     */
    bool hasZeroCross() const;

private:
    static const uint8_t PULSE_WIDTH_US = 10;  // TRIAC gate pulse duration in microseconds
    static const uint16_t MAX_DELAY_US = 9900; // Maximum delay from zero-cross (10ms = half-cycle at 50Hz)
    
    // Pin assignments
    uint8_t _triacPin;
    uint8_t _zeroCrossPin;
    
    // Dimming parameters
    uint8_t _dimmingPercent;
    bool _enabled;
    
    // Zero-cross detection and timing
    volatile bool _zeroCrossDetected;
    volatile unsigned long _zeroCrossTime;
    volatile bool _pulseFired;
    
    // Calculate delay from zero-cross (in microseconds) based on dimming level
    uint16_t calculateDelayMicroseconds(uint8_t percent) const;
    
    // Static interrupt handler
    static void staticZeroCrossISR();
    
    // Current instance pointer for ISR
    static TriacDimmer* _instance;
};

#endif // TRIAC_DIMMER_H
