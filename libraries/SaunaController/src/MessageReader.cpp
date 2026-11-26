#include "Arduino.h"
#include "SaunaMessages.h"
#include "MessageReader.h"

MessageReader::MessageReader(Stream& io, HeaterService& heaterService, DimmerLightService& insideService, DimmerLightService& outsideService)
    : _io(io),
      _lastCharTime(0),
      _lastMessageTime(0),
      _insideService(insideService),
      _outsideService(outsideService),
      _heaterService(heaterService)
{
    _currentMessage = "";
}

void MessageReader::readNextMessage()
{

    if (_io.available() > 0)
    {
        Serial.println("something");
        _lastReceivedChar = _io.read();
        _lastCharTime = millis();
        Serial.println("raw: 0x");
        Serial.println((uint8_t)_lastReceivedChar, HEX);
        Serial.println(" '");
        if (_lastReceivedChar >= 0x20) Serial.print(_lastReceivedChar);
        Serial.println("'");

        switch (_lastReceivedChar)
        {
            case MESSAGE_SEPERATOR:
                processMessage();
                _currentMessage = "";
                break;

            default:
                _currentMessage += _lastReceivedChar;
                break;
        }
    }
    else if (_currentMessage.length() > 0)
    {
Serial.println("nothing");
        // only treat as corrupted if no new char in 500ms
        if (millis() - _lastCharTime > 500) {
            Serial.println("corrupted: " + _currentMessage + "\n");
            _currentMessage = "";
        }
    }
}

void MessageReader::processMessage()
{
    if (_currentMessage.length() < MESSAGE_LENGTH)
    {
        Serial.println("corrupted: " + _currentMessage + "\n");
        _currentMessage = "";
        return;
    }

    char type = _currentMessage.charAt(0);
    String payload = _currentMessage.substring(1, MESSAGE_LENGTH);
    int base = (type == HEATER_MESSAGE) ? 16 : 10;
    int value = (int)strtol(payload.c_str(), nullptr, base);

    _lastMessageTime = millis();
    Serial.println("rx: " + _currentMessage + "\n");

    switch (type)
    {
        case INSIDE_LIGHT_MESSAGE:
            _insideService.setIntensity(value);
            break;
        case OUTSIDE_LIGHT_MESSAGE:
            _outsideService.setIntensity(value);
            break;
        case HEATER_MESSAGE:
            _heaterService.setTargetValue(value);
            break;
        default:
            break;
    }
}