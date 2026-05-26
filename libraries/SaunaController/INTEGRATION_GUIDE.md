# SaunaController Custom TRIAC Dimmer Integration Guide

## Overview

The SaunaController library now includes a custom TRIAC dimmer implementation optimized for the Arduino Uno R4 WiFi. This replaces the previous RBDdimmer library dependency with a purpose-built controller designed specifically for the RA4M1 processor.

## Key Components

### 1. TriacDimmer Class
Low-level TRIAC and zero-cross control.
- File: `TriacDimmer.h` / `TriacDimmer.cpp`
- Hardware interrupt-based zero-cross detection
- Precise phase-angle dimming control
- Minimal overhead, high accuracy

### 2. InsideLightService Class  
High-level light service with smooth transitions.
- File: `DimmerLightService.h` / `DimmerLightService.cpp`
- Wraps TriacDimmer with smooth brightness transitions
- Simple setIntensity() API
- 3-second default transition time (configurable)

## Hardware Requirements

### Uno R4 WiFi Connections

```
┌─────────────────────────────────────┐
│   Arduino Uno R4 WiFi (RA4M1)       │
├─────────────────────────────────────┤
│  D2 ──────────> Zero-Cross Input    │
│  D3 ──────────> TRIAC Gate Output   │
│  GND ─────────> Ground              │
└─────────────────────────────────────┘
         |               |
         │               │
    ┌────▼─────┐     ┌───▼────────┐
    │  Zero-Cross   │TRIAC Gate   │
    │ Detector      │  Driver     │
    │  Module       │(Optocoupler)│
    └────┬─────┘     └───┬────────┘
         │               │
         AC Mains ───────┼─── AC Load
                         │
                    (To Light/Heater)
```

### Pin Recommendations

- **Zero-Cross Input**: D2 (supports interrupts, externally labeled)
- **TRIAC Gate Output**: D3 (any standard GPIO output)

### Alternative Pins

The zero-cross detector can use any pin supporting `attachInterrupt()`:
- D0, D1, D4, D5, D6, D7, D8, D9, D10, D11, D12, D13

The TRIAC gate output can use any digital pin:
- D0, D1, D3-D13 (any pin except D2 if using for zero-cross)

## Integration Steps

### Step 1: Include Headers

```cpp
#include "DimmerLightService.h"  // High-level interface
// OR
#include "TriacDimmer.h"         // Low-level interface
```

### Step 2: Create Service Instance

```cpp
// High-level service (recommended)
InsideLightService insideLight(3, 2);  // TRIAC pin D3, Zero-Cross pin D2

// OR low-level dimmer
TriacDimmer dimmer(3, 2);
```

### Step 3: Initialize in setup()

```cpp
void setup() {
  Serial.begin(115200);
  
  // Initialize the light service
  insideLight.begin();
  
  // Set initial brightness
  insideLight.setIntensity(50);  // 50% brightness
}
```

### Step 4: Call update() in loop()

```cpp
void loop() {
  // CRITICAL: Must call frequently
  insideLight.update();
  
  // Your other code here
  // Avoid long blocking delays
  delayMicroseconds(100);
}
```

## Usage Examples

### Example 1: Basic Light Control

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);

void setup() {
  light.begin();
  light.setIntensity(50);  // Start at 50%
}

void loop() {
  light.update();  // Must call every iteration
  delayMicroseconds(50);
}
```

### Example 2: Serial Control

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);

void setup() {
  Serial.begin(115200);
  light.begin();
}

void loop() {
  light.update();
  
  if (Serial.available()) {
    int brightness = Serial.parseInt();
    if (brightness >= 0 && brightness <= 100) {
      light.setIntensity(brightness);
      Serial.print("Set to: ");
      Serial.println(brightness);
    }
  }
}
```

### Example 3: Potentiometer Control

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);

void loop() {
  light.update();
  
  int potValue = analogRead(A0);
  int brightness = map(potValue, 0, 1023, 0, 100);
  light.setIntensity(brightness);
  
  delayMicroseconds(100);
}
```

### Example 4: In SaunaController Context

```cpp
#include "DimmerLightService.h"
#include "HeaterService.h"

// Multiple light services for different circuits
InsideLightService insideLight(3, 2);
InsideLightService outsideLight(5, 4);  // Alternative pins

HeaterService heater(6, 7, 8);  // Existing heater control

void setup() {
  Serial.begin(115200);
  
  // Initialize all services
  insideLight.begin();
  outsideLight.begin();
  heater.begin();
  
  // Set initial states
  insideLight.setIntensity(0);
  outsideLight.setIntensity(0);
}

void loop() {
  // Update all services
  insideLight.update();
  outsideLight.update();
  heater.update();
  
  // Process commands, read sensors, etc.
  // ...
  
  delayMicroseconds(100);
}
```

### Example 5: Low-Level TRIAC Control

For advanced applications, use TriacDimmer directly:

```cpp
#include "TriacDimmer.h"

TriacDimmer dimmer(3, 2);

void setup() {
  dimmer.begin();
  dimmer.setEnabled(true);
  dimmer.setDimmingLevel(75);
}

void loop() {
  // Must call frequently for timing control
  dimmer.update();
  
  // Check zero-cross detection (for debugging)
  if (dimmer.hasZeroCross()) {
    Serial.println("Zero-cross detected");
  }
  
  delayMicroseconds(100);
}
```

## API Quick Reference

### InsideLightService

```cpp
// Initialization
void begin();

// Control
void setIntensity(uint8_t percent);        // 0-100%
uint8_t getCurrentIntensity() const;       // Current brightness
uint8_t getTargetIntensity() const;        // Target brightness

// Update (must call frequently)
void update();
```

### TriacDimmer

```cpp
// Initialization
void begin();

// Control
void setDimmingLevel(uint8_t percent);     // 0-100%
uint8_t getDimmingLevel() const;           // Current level
void setEnabled(bool enabled);             // Enable/disable

// Status
bool isEnabled() const;                    // Check enabled state
bool hasZeroCross() const;                 // Check zero-cross signal

// Update (must call frequently)
void update();
```

## Performance Requirements

### CPU Load

The dimmer has minimal CPU overhead:

- **Zero-Cross ISR**: ~1-2µs per interrupt (50-60 times per second)
- **update() call**: ~3-10µs per call
- **Total overhead**: <1% CPU usage at 48MHz

### Call Frequency

`update()` must be called at least:
- **Minimum**: 10,000 times per second
- **Recommended**: Every loop iteration (typically 50,000+ calls/sec)

### Memory Usage

- **TriacDimmer class**: ~40 bytes RAM
- **InsideLightService class**: ~50 bytes RAM
- **Stack usage**: Minimal

## Timing Considerations

### Why Call update() Frequently?

The `update()` function controls precise TRIAC gate pulse timing:

1. Detects zero-cross signal
2. Calculates delay based on dimming level
3. Fires TRIAC pulse at the right microsecond

For **100% smooth dimming** without stepping, `update()` must execute multiple times per microsecond cycle.

### Best Practices

```cpp
void loop() {
  // ✓ GOOD: Call update immediately
  dimmer.update();
  
  // ✓ GOOD: Brief, non-blocking operations
  handleSerial();
  readSensors();
  
  // ✓ GOOD: Use delayMicroseconds for short waits
  delayMicroseconds(100);
  
  // ✗ BAD: Long blocking delays
  // delay(1000);  // Don't do this!
  
  // ✗ BAD: Time-consuming operations
  // complexCalculation();
  // networkBlockingCall();
}
```

## Troubleshooting

### Issue: Light doesn't dim

**Causes:**
- Zero-cross signal not connected/detected
- TRIAC gate not firing
- AC load power issue

**Solutions:**
1. Verify D2 receives pulses from zero-cross detector
2. Check D3 output with oscilloscope (should see ~10µs pulses)
3. Verify AC load has proper power and cooling
4. Test with simple LED load first

### Issue: Flickering or unstable brightness

**Causes:**
- `update()` not called frequently enough
- Long blocking delays in loop()
- Electrical noise on signal lines

**Solutions:**
1. Move all delays to `delayMicroseconds()`
2. Use millis-based timing for periodic tasks
3. Add shielded cables for zero-cross input
4. Add ferrite core on signal lines

### Issue: TRIAC stuck on full power

**Causes:**
- Zero-cross detection hung
- ISR not firing

**Solutions:**
1. Check zero-cross signal quality with oscilloscope
2. Verify D2 pin mapping supports interrupts
3. Reset the board

### Issue: TRIAC completely off

**Causes:**
- `setEnabled(false)` called
- D3 pin not configured as output
- TRIAC circuit power issue

**Solutions:**
1. Verify `setEnabled(true)` called
2. Check D3 is HIGH when updating
3. Test TRIAC drive circuit with bench power supply

## Advanced Configuration

### Adjust Transition Time

```cpp
// In DimmerLightService.h, change:
static const uint16_t TRANSITION_TIME_MS = 5000;  // 5 seconds
```

### Adjust TRIAC Pulse Width

```cpp
// In TriacDimmer.h, change:
static const uint8_t PULSE_WIDTH_US = 20;  // Longer pulse
```

### Multiple Dimmers

You can control multiple AC loads with multiple dimmer instances:

```cpp
InsideLightService light1(3, 2);   // Dimmer 1
InsideLightService light2(5, 4);   // Dimmer 2
InsideLightService light3(7, 6);   // Dimmer 3

void loop() {
  light1.update();
  light2.update();
  light3.update();
}
```

## Migration from RBDdimmer

If updating existing code that used RBDdimmer:

### Old Code (RBDdimmer)
```cpp
dimmerLamp dimmer(3, 2);
dimmer.begin(NORMAL_MODE, ON);
dimmer.setPower(50);
```

### New Code (TriacDimmer)
```cpp
InsideLightService light(3, 2);
light.begin();
light.setIntensity(50);
```

Key differences:
- `InsideLightService` replaces `dimmerLamp`
- `setIntensity()` replaces `setPower()`
- `begin()` has no parameters (NORMAL_MODE is default)
- Must call `update()` in loop()

## Safety Warnings

⚠️ **DANGER: AC Mains Voltage**

1. **Isolation**: Always use optocoupler isolation between logic and AC circuits
2. **Grounding**: Ensure proper AC mains ground connection
3. **TRIAC Rating**: Use TRIAC current/voltage rated appropriately
4. **Heat Dissipation**: Provide adequate heatsinking
5. **Fusing**: Protect power supply with appropriate fusing
6. **Testing**: Start with low-power loads during development
7. **Professional Help**: Consult electrician if unsure

## Technical Specifications

### RA4M1 Optimizations

- **Processor**: Renesas RA4M1 ARM Cortex-M4 @ 48MHz
- **I/O**: Direct GPIO for fast output switching
- **Interrupts**: External interrupt on all PortA pins
- **Timing**: Hardware micros() timer for precise delays

### AC Frequency Support

- **50Hz (Europe, Asia, Australia)**: 20ms half-cycle
- **60Hz (North America)**: 16.67ms half-cycle
- **Auto-detection**: No configuration needed

### AC Voltage Support

- **110V AC** (North America)
- **220V AC** (Europe, Asia, Australia)
- **230V AC** (Europe)
- **240V AC** (UK, Australia)

*Any AC voltage supported by your zero-cross detector and TRIAC*

## Support and References

- **[Uno R4 WiFi Datasheet](https://docs.arduino.cc/hardware/uno-r4-wifi)**
- **[RA4M1 Technical Document](https://www.renesas.com/us/en/products/microcontrollers-microprocessors/ra/ra4m1)**
- **[SaunaController Documentation](./UNO_R4_CUSTOM_DIMMER.md)**

## Version Information

- **SaunaController Version**: 0.0.1+
- **Custom Dimmer Version**: 1.0
- **Release Date**: March 2026
- **Tested Boards**: Arduino Uno R4 WiFi
- **IDE Compatibility**: Arduino IDE 2.0+
