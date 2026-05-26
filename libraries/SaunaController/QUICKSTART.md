# Quick Start: Custom TRIAC Dimmer for Uno R4 WiFi

## 5-Minute Setup

### 1. Hardware Setup (2 minutes)
```
Arduino Uno R4 WiFi
├── D2 → Connect to Zero-Cross Detector (AC sync signal)
├── D3 → Connect to TRIAC Gate Driver (via optocoupler)
└── GND → Common ground with AC circuit
```

**Minimum Components Needed:**
- Zero-cross detector module
- Optocoupler + TRIAC + resistors
- AC load (light bulb, heater, etc.)

### 2. Create Your Sketch (3 minutes)

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);  // TRIAC=D3, ZeroCross=D2

void setup() {
  Serial.begin(115200);
  light.begin();
  light.setIntensity(50);  // Start at 50%
}

void loop() {
  light.update();  // ← CRITICAL: Call this every loop!
  
  // Optional: Smooth transition example
  // light.setIntensity(100);  // Fade to 100% over 3 seconds
  
  delayMicroseconds(100);
}
```

### 3. Upload and Test (Done!)

## Common Tasks

### Control via Serial
```cpp
void loop() {
  light.update();
  
  if (Serial.available()) {
    int brightness = Serial.parseInt();
    if (brightness >= 0 && brightness <= 100) {
      light.setIntensity(brightness);
    }
  }
}
```

**Send from Serial Monitor:**
- `0` - Off
- `50` - Half brightness
- `100` - Full brightness

### Control via Potentiometer
```cpp
void loop() {
  light.update();
  
  int potValue = analogRead(A0);
  int brightness = map(potValue, 0, 1023, 0, 100);
  light.setIntensity(brightness);
  
  delayMicroseconds(100);
}
```

### Smooth Transitions
```cpp
void loop() {
  light.update();
  
  // Dimmer smoothly transitions to new value over 3 seconds
  light.setIntensity(75);
}
```

### Check Current Brightness
```cpp
Serial.print("Current: ");
Serial.print(light.getCurrentIntensity());
Serial.println("%");

Serial.print("Target: ");
Serial.print(light.getTargetIntensity());
Serial.println("%");
```

## API Cheat Sheet

### Key Methods
```cpp
light.begin();                    // Init (call once in setup)
light.update();                   // Update (call in loop)
light.setIntensity(0-100);       // Set brightness
light.getCurrentIntensity();      // Get current brightness
light.getTargetIntensity();       // Get target brightness
```

### Parameters (all methods take uint8_t 0-100)
- `0` = OFF
- `1-99` = Dimmed
- `100` = Full brightness

## Troubleshooting

### Light Won't Turn On
1. Check D2 connection (should receive ~40-100ms pulses)
2. Check D3 output (should see ~10µs pulses when brightness > 0)
3. Verify AC load has power

### Flickering or Unstable
1. **Ensure** `update()` is called every loop iteration
2. Remove or shorten any `delay()` calls
3. Use `delayMicroseconds(100)` instead

### "It's too slow to respond"
- Call `update()` more frequently
- Reduce transition time in `DimmerLightService.h`

## LED Indicator Hack (For Testing)

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);

void setup() {
  light.begin();
  pinMode(13, OUTPUT);  // Uno R4 built-in LED
}

void loop() {
  light.update();
  
  // Light LED to show activity
  digitalWrite(13, light.getDimmingLevel() > 0 ? HIGH : LOW);
  
  // Increment brightness every 5 seconds
  static unsigned long lastTime = 0;
  if (millis() - lastTime > 5000) {
    lastTime = millis();
    static int level = 0;
    light.setIntensity(level);
    level = (level + 20) % 120;
  }
  
  delayMicroseconds(100);
}
```

## Pin Options

### Recommended (Default)
- D2 = Zero-Cross input (labeled on board)
- D3 = TRIAC output

### Alternative Pins
Any of these pin combinations will work:
```cpp
InsideLightService light(3, 2);   // Default
InsideLightService light(5, 4);   // Alt 1
InsideLightService light(7, 6);   // Alt 2
InsideLightService light(9, 8);   // Alt 3
```

*Note: Zero-cross pin must support `attachInterrupt()` (all pins on Uno R4)*

## Performance Check

If you think your dimmer isn't working well:

1. **Check call frequency**
   ```cpp
   static int count = 0;
   void loop() {
     count++;
     light.update();
     
     if (millis() % 1000 == 0) {
       Serial.print("Calls/sec: ");
       Serial.println(count);
       count = 0;
     }
   }
   ```
   *Should show 50,000+ calls/sec*

2. **Monitor brightness changes**
   ```cpp
   static uint8_t lastBrightness = 0;
   void loop() {
     light.update();
     
     if (light.getCurrentIntensity() != lastBrightness) {
       lastBrightness = light.getCurrentIntensity();
       Serial.println(lastBrightness);
     }
   }
   ```

## Advanced: Multiple Lights

```cpp
#include "DimmerLightService.h"

InsideLightService light1(3, 2);   // Light 1
InsideLightService light2(5, 4);   // Light 2
InsideLightService light3(7, 6);   // Light 3

void setup() {
  light1.begin();
  light2.begin();
  light3.begin();
}

void loop() {
  light1.update();
  light2.update();
  light3.update();
  
  // Control them independently
  light1.setIntensity(50);
  light2.setIntensity(100);
  light3.setIntensity(25);
  
  delayMicroseconds(100);
}
```

## Safety Notes

⚠️ **AC Mains Is Dangerous**

1. **Always use optocoupler** - Isolates logic from AC power
2. **Proper grounding** - Essential for safety
3. **TRIAC rating** - Must handle your load's voltage/current
4. **Don't touch AC parts** while power is on
5. **Start with small loads** - Test with LED lights first
6. **Get help if unsure** - Consult an electrician

## Next Steps

### For More Details
- See `INTEGRATION_GUIDE.md` for complete documentation
- See `UNO_R4_CUSTOM_DIMMER.md` for technical details
- See `FILE_STRUCTURE_GUIDE.md` for file list

### To Test Your Setup
1. Load `examples/UnoR4TriacDimmerExample/`
2. Send values via Serial Monitor
3. Observe light dimming smoothly

### For Diagnostics
```cpp
#include "TriacDimmerDiagnostics.h"

void setup() {
  Serial.begin(115200);
  light.begin();
  runFullSystemDiagnostic(light._dimmer, 2, 3);  // Run tests
}

void loop() {
  light.update();
}
```

## Support

**Still having issues?** Check these:

1. **Hardware**: Verify connections with multimeter
2. **Zero-cross**: Scope pin D2 - should see pulses at 50/60Hz
3. **TRIAC output**: Scope pin D3 - should see 10µs pulses
4. **Update frequency**: Should be 50,000+ calls/sec
5. **Power supply**: Verify AC circuit has proper power

## Example: Complete Sauna Light Controller

```cpp
#include "DimmerLightService.h"

InsideLightService light(3, 2);

void setup() {
  Serial.begin(115200);
  light.begin();
  Serial.println("Sauna Light Ready");
}

void loop() {
  light.update();
  
  // Check for serial commands
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    
    if (cmd == "ON") {
      light.setIntensity(100);
      Serial.println("Light: ON");
    } 
    else if (cmd == "OFF") {
      light.setIntensity(0);
      Serial.println("Light: OFF");
    }
    else if (cmd == "DIM") {
      light.setIntensity(30);
      Serial.println("Light: DIM");
    }
    else {
      int level = cmd.toInt();
      if (level >= 0 && level <= 100) {
        light.setIntensity(level);
        Serial.print("Light: ");
        Serial.print(level);
        Serial.println("%");
      }
    }
  }
  
  delayMicroseconds(100);
}
```

---

**That's it!** Your TRIAC dimmer is now running on Uno R4 WiFi. 🎉

For complete details, see the main documentation files.
