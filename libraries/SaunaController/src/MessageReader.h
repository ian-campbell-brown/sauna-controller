#ifndef MessageReader_h
#define MessageReader_h

#include "Arduino.h"
#include "SaunaMessages.h"
#include "HeaterService.h"
#include "DimmerLightService.h"

const char INSIDE_LIGHT_MESSAGE = 'I';
const char OUTSIDE_LIGHT_MESSAGE = 'O';
const char HEATER_MESSAGE = 'H';
const char ON_MESSAGE = '1';
const char OFF_MESSAGE = '0';
const char MESSAGE_SEPERATOR = '|';
const uint8_t MESSAGE_LENGTH = 3;

class MessageReader
{
    public:
        MessageReader(Stream& io, HeaterService& heaterService, DimmerLightService& insideService, DimmerLightService& outsideService);

        void readNextMessage();

        void update();

        unsigned long lastMessageTime() const { return _lastMessageTime; }
    private:
        void processMessage();

        Stream& _io;
        char _lastReceivedChar;
        unsigned long _lastCharTime;
        unsigned long _lastMessageTime;
        String _currentMessage;

        DimmerLightService& _insideService;
        DimmerLightService& _outsideService;
        HeaterService& _heaterService;
};

#endif