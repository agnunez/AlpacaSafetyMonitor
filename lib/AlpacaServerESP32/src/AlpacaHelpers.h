#pragma once
#include <Arduino.h>

// settings
#define ALPACA_MAX_DEVICES 8

#define ALPACA_DISCOVERY_HEADER "alpacadiscovery"
#define ALPACA_DISCOVERY_LENGTH 64

// discovery package
typedef struct
{
    private:
        char _header[15];
        char _version;
        char _reserved[48];
    public:
        bool valid() { return strncmp(_header, ALPACA_DISCOVERY_HEADER, 15) == 0; }
        char version() { return _version; }
} AlpacaDiscoveryPacket;
static_assert(sizeof(AlpacaDiscoveryPacket) == ALPACA_DISCOVERY_LENGTH, "Wrong size of struct");

// Driver / server identity (the version itself comes from include/version.h: FW_VERSION)
#define ALPACA_DRIVER_INFO "ESP32 Ascom Alpaca driver by Njaal Brekke & @agnuca"
#define ALPACA_MANUFACTURER "AlpacaESP32"
#define ALPACA_JSON_TYPE "application/json"
#define ALPACA_DEVICE_COMMAND "/api/v1/%s/%d/%s"
#define ALPACA_SETUP_COMMAND "/setup/v1/%s/%d/setup"
