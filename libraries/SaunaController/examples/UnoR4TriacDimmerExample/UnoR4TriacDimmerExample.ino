/**
 * Custom TRIAC Dimmer Example for Arduino Uno R4 WiFi
 * 
 * This example demonstrates the custom zero-crossing detection and TRIAC control
 * optimized for the Uno R4's RA4M1 processor.
 * 
 * Hardware Setup:
 * - D2: Zero-cross detector input (AC mains sync signal)
 * - D3: TRIAC gate drive output (to optocoupler/TRIAC)
 * 
 * This example controls light brightness via Serial input.
 * Send values 0-100 to set brightness, or control via potentiometer.
 */

#include "TriacDimmer.h"

// Create TRIAC dimmer instance
// Constructor: TriacDimmer(triacPin, zeroCrossPin)
TriacDimmer dimmer(3, 2);  // TRIAC gate on D3, Zero-cross input on D2

// Serial command buffer
String inputBuffer = "";

void setup() {
  Serial.begin(115200);
  
  // Wait for serial connection to establish
  while (!Serial) {
    delay(10);
  }
  
  // Initialize the TRIAC dimmer
  dimmer.begin();
  dimmer.setEnabled(true);
  
  // Set initial brightness to 50%
  dimmer.setDimmingLevel(50);
  
  // Print welcome message
  printWelcome();
}

void loop() {
  // CRITICAL: Call update() frequently to maintain accurate dimming
  // This controls the TRIAC gate pulse timing
  dimmer.update();
  
  // Read potentiometer if available
  potentiometerControl();
  
  // Process serial commands
  serialControl();
  
  // Use minimal delay to allow frequent update() calls
  delayMicroseconds(100);
}

/**
 * Potentiometer Control
 * Connect potentiometer to A0 for manual brightness control
 */
void potentiometerControl() {
  static unsigned long lastReadTime = 0;
  unsigned long now = millis();
  
  // Read potentiometer every 100ms to avoid excessive updates
  if (now - lastReadTime >= 100) {
    lastReadTime = now;
    
    // Read analog input (0-1023)
    int potValue = analogRead(A0);
    
    // Convert to brightness percentage (0-100)
    uint8_t brightness = map(potValue, 0, 1023, 0, 100);
    
    // Update dimmer
    dimmer.setDimmingLevel(brightness);
  }
}

/**
 * Serial Command Control
 * Commands:
 *   0-100     Set brightness level
 *   STATUS    Show current status
 *   ON        Enable dimmer
 *   OFF       Disable dimmer
 *   HELP      Show help message
 */
void serialControl() {
  while (Serial.available() > 0) {
    char c = Serial.read();
    
    // Handle newline as command terminator
    if (c == '\n' || c == '\r') {
      if (inputBuffer.length() > 0) {
        processCommand(inputBuffer);
        inputBuffer = "";
      }
    } else if (c >= 32 && c < 127) {  // Printable ASCII
      inputBuffer += c;
    }
  }
}

/**
 * Process serial commands
 */
void processCommand(String command) {
  command.toUpperCase();
  command.trim();
  
  // Try to parse as a number (0-100)
  if (command.length() > 0 && isDigit(command[0])) {
    int brightness = command.toInt();
    if (brightness >= 0 && brightness <= 100) {
      dimmer.setDimmingLevel(brightness);
      Serial.print("Brightness set to: ");
      Serial.print(brightness);
      Serial.println("%");
    } else {
      Serial.println("Error: Brightness must be 0-100");
    }
    return;
  }
  
  // Process text commands
  if (command == "STATUS") {
    printStatus();
  } 
  else if (command == "ON") {
    dimmer.setEnabled(true);
    Serial.println("Dimmer enabled");
  } 
  else if (command == "OFF") {
    dimmer.setEnabled(false);
    Serial.println("Dimmer disabled");
  } 
  else if (command == "HELP") {
    printHelp();
  }
  else {
    Serial.println("Unknown command. Type HELP for more information.");
  }
}

/**
 * Print current dimmer status
 */
void printStatus() {
  Serial.println("\n========== Dimmer Status ==========");
  Serial.print("Enabled: ");
  Serial.println(dimmer.isEnabled() ? "Yes" : "No");
  Serial.print("Current Brightness: ");
  Serial.print(dimmer.getDimmingLevel());
  Serial.println("%");
  Serial.print("Zero-Cross Detected: ");
  Serial.println(dimmer.hasZeroCross() ? "Yes" : "No");
  Serial.println("===================================\n");
}

/**
 * Print welcome message
 */
void printWelcome() {
  Serial.println("\n");
  Serial.println("╔════════════════════════════════════════════╗");
  Serial.println("║   TRIAC Dimmer - Arduino Uno R4 WiFi      ║");
  Serial.println("║   Custom Zero-Cross Control               ║");
  Serial.println("╚════════════════════════════════════════════╝");
  Serial.println();
  Serial.println("Hardware Pins:");
  Serial.println("  - D2: Zero-Cross Input (AC mains sync)");
  Serial.println("  - D3: TRIAC Gate Output (to optocoupler)");
  Serial.println("  - A0: Optional Potentiometer Input");
  Serial.println();
  printHelp();
}

/**
 * Print help message
 */
void printHelp() {
  Serial.println("\nAvailable Commands:");
  Serial.println("  0-100      Set brightness level");
  Serial.println("  STATUS     Show current status");
  Serial.println("  ON         Enable dimmer");
  Serial.println("  OFF        Disable dimmer");
  Serial.println("  HELP       Show this help message");
  Serial.println();
}

// Utility function to check if character is a digit
bool isDigit(char c) {
  return c >= '0' && c <= '9';
}

/**
 * Advanced Example: Automated Dimming Sequence
 * Uncomment the call in loop() to use this
 */
void automatedDimmingSequence() {
  static unsigned long lastChangeTime = 0;
  unsigned long now = millis();
  
  // Change brightness every 2 seconds
  if (now - lastChangeTime >= 2000) {
    lastChangeTime = now;
    
    static uint8_t brightness = 0;
    static int8_t direction = 1;
    
    brightness += direction * 10;
    
    if (brightness >= 100) {
      brightness = 100;
      direction = -1;
    } else if (brightness <= 0) {
      brightness = 0;
      direction = 1;
    }
    
    dimmer.setDimmingLevel(brightness);
    
    Serial.print("Brightness: ");
    Serial.print(brightness);
    Serial.println("%");
  }
}

/**
 * Performance Monitoring Example
 * Use this to verify update() is being called frequently enough
 */
void performanceMonitor() {
  static unsigned long lastCheckTime = 0;
  static uint32_t updateCount = 0;
  
  updateCount++;
  
  unsigned long now = millis();
  if (now - lastCheckTime >= 1000) {  // Check every second
    Serial.print("Update calls per second: ");
    Serial.println(updateCount);
    updateCount = 0;
    lastCheckTime = now;
  }
}
