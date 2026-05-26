#include <Arduino.h>
#include <SoftwareSerial.h>
#include <MessageReader.h>

// pin assignments
const int INSIDE_LIGHT_PIN        = 3;
const int OUTSIDE_LIGHT_PIN       = 5;
const int HEATER_PIN              = 13;
const int HEATER_PRECHARGE_PIN1   = 11;
const int HEATER_PRECHARGE_PIN2   = 12;
const int HEATER_OVERRIDE_PIN     = 7;
const int LINK_RX_PIN             = 10; // wired to thermostat TX3 (pin 14)
const int LINK_TX_PIN             = 9;  // wired to thermostat RX3 (pin 15)

SoftwareSerial link(LINK_RX_PIN, LINK_TX_PIN);

DimmerLightService insideService(INSIDE_LIGHT_PIN, 2);
DimmerLightService outsideService(OUTSIDE_LIGHT_PIN, 2);
HeaterService heaterService(HEATER_PIN, HEATER_PRECHARGE_PIN1, HEATER_PRECHARGE_PIN2, HEATER_OVERRIDE_PIN);

MessageReader reader(link, heaterService, insideService, outsideService);

void setup() {
    Serial.begin(115200); // USB debug only
    link.begin(9600);     // inter-board link, matches thermostat
}


void loop() {
    reader.readNextMessage();
    insideService.update();
    outsideService.update();
    heaterService.update();
}
