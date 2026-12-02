#pragma once

#include <Arduino.h>
#include <Update.h>
#include <ESPAsyncWebServer.h>
#include <functional>
#include "version.h"

// Web OTA: POST /api/ota/upload (firmware, U_FLASH) and POST /api/ota/fs (SPIFFS image, U_SPIFFS).
// Rules for both: authenticated, refused (409) while the roof is moving, Update.begin() BEFORE any
// abort path, optional MD5 via header X-Update-MD5, firmware magic byte 0xE9 checked on the first
// chunk (400, no reboot), reboot only after Update.end(true) succeeded.
class OTAHandler {
public:
    // roofMoving: returns true while the roof is Opening/Closing (OTA is refused then)
    void registerEndpoints(AsyncWebServer* server, std::function<bool()> roofMoving);
    const char* currentVersion() const;
    // True while an image is being written (the main loop must not touch SPIFFS meanwhile)
    bool busy() const { return _busy; }

private:
    volatile bool _busy = false;
};
