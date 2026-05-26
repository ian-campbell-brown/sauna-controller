#include <Arduino.h>
#include <MessageReader.h>

// pin assignments
const int INSIDE_LIGHT_PIN        = 3;
const int OUTSIDE_LIGHT_PIN       = 5;
const int HEATER_PIN              = 13;
const int HEATER_PRECHARGE_PIN1   = 11;
const int HEATER_PRECHARGE_PIN2   = 12;
const int HEATER_OVERRIDE_PIN     = 7;

DimmerLightService insideService(INSIDE_LIGHT_PIN, 2);
DimmerLightService outsideService(OUTSIDE_LIGHT_PIN, 2);
HeaterService heaterService(HEATER_PIN, HEATER_PRECHARGE_PIN1, HEATER_PRECHARGE_PIN2, HEATER_OVERRIDE_PIN);

MessageReader reader(heaterService, insideService, outsideService);

void setup() {
    Serial.begin(9600);
}


void loop() {
    reader.readNextMessage();
    insideService.update();
    outsideService.update();
    heaterService.update();
}
