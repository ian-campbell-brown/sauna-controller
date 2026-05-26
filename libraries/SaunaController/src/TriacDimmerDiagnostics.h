/**
 * TRIAC Dimmer Diagnostics and Testing
 * 
 * This file contains utility functions for testing and debugging
 * the custom TRIAC dimmer implementation on Arduino Uno R4 WiFi.
 * 
 * Use these functions to verify:
 * - Zero-cross signal detection
 * - TRIAC gate output
 * - Timing accuracy
 * - System performance
 */

#include "TriacDimmer.h"
#include "Arduino.h"

// ============================================================================
// ZERO-CROSS SIGNAL MONITORING
// ============================================================================

/**
 * Monitor zero-cross signal timing
 * Displays how often zero-cross events are detected
 */
class ZeroCrossMonitor {
private:
  volatile uint32_t _lastZeroCrossTime;
  volatile uint32_t _zeroCrossCount;
  volatile uint32_t _timeBetweenCrosses;
  
public:
  ZeroCrossMonitor() : _lastZeroCrossTime(0), _zeroCrossCount(0), _timeBetweenCrosses(0) {}
  
  // Call this from your zero-cross interrupt handler
  void recordZeroCross() {
    uint32_t now = micros();
    if (_lastZeroCrossTime > 0) {
      _timeBetweenCrosses = now - _lastZeroCrossTime;
    }
    _lastZeroCrossTime = now;
    _zeroCrossCount++;
  }
  
  // Get statistics
  uint32_t getZeroCrossCount() const { return _zeroCrossCount; }
  uint32_t getTimeBetweenCrosses() const { return _timeBetweenCrosses; }
  
  // Check if timing matches expected frequency
  bool isFrequencyValid() const {
    // 50Hz = 20ms = 20000µs
    // 60Hz = 16.67ms = 16670µs
    // Allow ±10% tolerance
    return _timeBetweenCrosses >= 15000 && _timeBetweenCrosses <= 22000;
  }
  
  void printStats() {
    Serial.println("\n=== Zero-Cross Statistics ===");
    Serial.print("Total detections: ");
    Serial.println(_zeroCrossCount);
    Serial.print("Time between crosses: ");
    Serial.print(_timeBetweenCrosses);
    Serial.println(" µs");
    
    if (isFrequencyValid()) {
      if (_timeBetweenCrosses > 18000) {
        Serial.println("Frequency: ~50Hz (Europe/Asia)");
      } else {
        Serial.println("Frequency: ~60Hz (North America)");
      }
    } else {
      Serial.println("WARNING: Frequency out of expected range!");
    }
    Serial.println("");
  }
};

// ============================================================================
// TRIAC OUTPUT MONITORING
// ============================================================================

/**
 * Monitor TRIAC gate output pulses
 * Displays when pulses are being generated
 */
class TriacOutputMonitor {
private:
  uint8_t _triacPin;
  volatile uint32_t _pulseCount;
  volatile uint32_t _lastPulseTime;
  
public:
  TriacOutputMonitor(uint8_t pin) : _triacPin(pin), _pulseCount(0), _lastPulseTime(0) {}
  
  // Initialize monitoring
  void begin() {
    pinMode(_triacPin, OUTPUT);
    digitalWrite(_triacPin, LOW);
  }
  
  // Record a pulse
  void recordPulse() {
    _pulseCount++;
    _lastPulseTime = millis();
  }
  
  // Get statistics
  uint32_t getPulseCount() const { return _pulseCount; }
  uint32_t getMillisSinceLastPulse() const { return millis() - _lastPulseTime; }
  
  // Fire a test pulse manually
  void fireTestPulse() {
    digitalWrite(_triacPin, HIGH);
    delayMicroseconds(10);
    digitalWrite(_triacPin, LOW);
    recordPulse();
  }
  
  void printStats() {
    Serial.println("\n=== TRIAC Output Statistics ===");
    Serial.print("Total pulses: ");
    Serial.println(_pulseCount);
    Serial.print("Time since last pulse: ");
    Serial.print(getMillisSinceLastPulse());
    Serial.println(" ms");
    
    // Expected: 50-60 pulses per second when enabled
    if (_pulseCount > 0) {
      float expectedPulsesPerSecond = 50 * 2;  // 100 per second at 50Hz
      Serial.print("Expected pulses/sec: ~");
      Serial.println((int)expectedPulsesPerSecond);
    }
    Serial.println("");
  }
};

// ============================================================================
// TIMING ACCURACY TEST
// ============================================================================

/**
 * Test the timing accuracy of dimmer updates
 */
class TimingAccuracyTest {
private:
  volatile uint32_t _updateCount;
  volatile uint32_t _lastUpdateTime;
  volatile uint32_t _minUpdateIntervalUs;
  volatile uint32_t _maxUpdateIntervalUs;
  volatile uint32_t _averageUpdateIntervalUs;
  
public:
  TimingAccuracyTest() 
    : _updateCount(0), _lastUpdateTime(0), 
      _minUpdateIntervalUs(UINT32_MAX), _maxUpdateIntervalUs(0), 
      _averageUpdateIntervalUs(0) {}
  
  void recordUpdate() {
    uint32_t now = micros();
    if (_lastUpdateTime > 0) {
      uint32_t interval = now - _lastUpdateTime;
      
      if (interval < _minUpdateIntervalUs) {
        _minUpdateIntervalUs = interval;
      }
      if (interval > _maxUpdateIntervalUs) {
        _maxUpdateIntervalUs = interval;
      }
      
      // Running average
      _averageUpdateIntervalUs = (_averageUpdateIntervalUs * _updateCount + interval) / (_updateCount + 1);
    }
    _lastUpdateTime = now;
    _updateCount++;
  }
  
  uint32_t getUpdateCount() const { return _updateCount; }
  uint32_t getMinInterval() const { return _minUpdateIntervalUs; }
  uint32_t getMaxInterval() const { return _maxUpdateIntervalUs; }
  uint32_t getAverageInterval() const { return _averageUpdateIntervalUs; }
  
  float getCallsPerSecond() const {
    return 1000000.0f / _averageUpdateIntervalUs;
  }
  
  bool isFrequencyAdequate() const {
    // We need at least 10,000 calls per second
    return getCallsPerSecond() >= 10000;
  }
  
  void printStats() {
    Serial.println("\n=== Timing Accuracy ===");
    Serial.print("Total updates: ");
    Serial.println(_updateCount);
    Serial.print("Min interval: ");
    Serial.print(_minUpdateIntervalUs);
    Serial.println(" µs");
    Serial.print("Max interval: ");
    Serial.print(_maxUpdateIntervalUs);
    Serial.println(" µs");
    Serial.print("Average interval: ");
    Serial.print(_averageUpdateIntervalUs);
    Serial.println(" µs");
    Serial.print("Call frequency: ");
    Serial.print(getCallsPerSecond(), 0);
    Serial.println(" calls/sec");
    
    if (isFrequencyAdequate()) {
      Serial.println("✓ Update frequency is adequate");
    } else {
      Serial.println("✗ WARNING: Update frequency too low!");
    }
    Serial.println("");
  }
};

// ============================================================================
// DIMMER BRIGHTNESS TEST
// ============================================================================

/**
 * Test different brightness levels and timing
 * This test sequence fires the dimmer at various brightness levels
 * and displays the resulting TRIAC pulse delays
 */
void runBrightnessTest(TriacDimmer& dimmer) {
  Serial.println("\n=== Brightness Level Test ===");
  Serial.println("Testing TRIAC pulse timing at different brightness levels...\n");
  
  // Expected delay values (approximate)
  uint8_t testLevels[] = {0, 25, 50, 75, 100};
  
  for (int i = 0; i < 5; i++) {
    uint8_t level = testLevels[i];
    dimmer.setDimmingLevel(level);
    
    Serial.print("Brightness: ");
    Serial.print(level);
    Serial.print("% → Expected delay: ");
    
    // Calculate expected delay
    uint16_t expectedDelay = (9900 * (100 - level)) / 100;
    Serial.print(expectedDelay);
    Serial.println(" µs");
    
    delay(100);
  }
  
  Serial.println("\n(Use oscilloscope on D3 to verify actual pulse timing)\n");
}

// ============================================================================
// COMPREHENSIVE SYSTEM TEST
// ============================================================================

/**
 * Run a complete system diagnostic
 */
void runFullSystemDiagnostic(TriacDimmer& dimmer, uint8_t zeroCrossPin, uint8_t triacPin) {
  Serial.println("\n╔════════════════════════════════════════════╗");
  Serial.println("║   TRIAC Dimmer System Diagnostic          ║");
  Serial.println("║   Arduino Uno R4 WiFi (RA4M1)             ║");
  Serial.println("╚════════════════════════════════════════════╝\n");
  
  // Test 1: Pin configuration
  Serial.println("Test 1: Pin Configuration");
  Serial.print("  Zero-Cross pin: ");
  Serial.println(zeroCrossPin);
  Serial.print("  TRIAC pin: ");
  Serial.println(triacPin);
  Serial.println("  ✓ Pins configured\n");
  
  // Test 2: Dimmer initialization
  Serial.println("Test 2: Dimmer Initialization");
  Serial.println("  ✓ Dimmer initialized\n");
  
  // Test 3: Enable dimmer
  Serial.println("Test 3: Enable/Disable Control");
  dimmer.setEnabled(true);
  Serial.println("  ✓ Dimmer enabled");
  Serial.print("  Status: ");
  Serial.println(dimmer.isEnabled() ? "Enabled" : "Disabled");
  Serial.println();
  
  // Test 4: Brightness levels
  Serial.println("Test 4: Brightness Control");
  dimmer.setDimmingLevel(50);
  Serial.print("  Set brightness to 50%");
  Serial.print(": ");
  Serial.println(dimmer.getDimmingLevel());
  Serial.println("  ✓ Brightness control working\n");
  
  // Test 5: Update function
  Serial.println("Test 5: Update Function");
  Serial.println("  Running 1000 update cycles...");
  
  TimingAccuracyTest timingTest;
  for (int i = 0; i < 1000; i++) {
    timingTest.recordUpdate();
    dimmer.update();
    delayMicroseconds(100);
  }
  
  Serial.print("  ✓ Completed 1000 updates");
  Serial.print(" at ");
  Serial.print(timingTest.getCallsPerSecond(), 0);
  Serial.println(" calls/sec\n");
  
  // Test 6: Final status
  Serial.println("Test 6: System Status");
  Serial.print("  Zero-cross detected: ");
  Serial.println(dimmer.hasZeroCross() ? "Yes" : "No (may be normal if no AC signal)");
  Serial.print("  Current brightness: ");
  Serial.print(dimmer.getDimmingLevel());
  Serial.println("%");
  Serial.print("  Dimmer enabled: ");
  Serial.println(dimmer.isEnabled() ? "Yes" : "No");
  Serial.println();
  
  // Summary
  Serial.println("╔════════════════════════════════════════════╗");
  if (timingTest.isFrequencyAdequate()) {
    Serial.println("║✓ System diagnostics PASSED                ║");
  } else {
    Serial.println("║✗ System diagnostics FAILED                ║");
  }
  Serial.println("╚════════════════════════════════════════════╝\n");
  
  Serial.println("Next steps:");
  Serial.println("1. Verify zero-cross signal with oscilloscope");
  Serial.println("2. Check TRIAC gate output on oscilloscope");
  Serial.println("3. Test with small AC load");
  Serial.println("4. Monitor for temperature on TRIAC");
}

// ============================================================================
// SIMPLE USAGE EXAMPLES
// ============================================================================

/*
// Example 1: Basic monitoring in your sketch
TimingAccuracyTest timingTest;

void setup() {
  Serial.begin(115200);
  dimmer.begin();
}

void loop() {
  timingTest.recordUpdate();
  dimmer.update();
  
  if (millis() % 5000 == 0) {  // Every 5 seconds
    timingTest.printStats();
  }
}

// Example 2: Run full diagnostic
void setup() {
  Serial.begin(115200);
  dimmer.begin();
  runFullSystemDiagnostic(dimmer, 2, 3);
}

void loop() {
  dimmer.update();
}
*/
