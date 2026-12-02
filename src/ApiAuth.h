#pragma once
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include "SettingsManager.h"

// Interim API key protection for configuration / mutating endpoints.
// No key configured (empty) = open access (backwards compatible).

// Must be called once at startup; the key is read live from the settings (hardware().api_key).
void apiAuthInit(const SettingsManager* settings);

// true if no key is configured, or the request carries the right key in the
// X-Api-Key header or in an "apikey" query/form parameter (names case-insensitive).
bool apiAuthorized(AsyncWebServerRequest* request);

// Sends 401 {"error":"api key required"}
void apiSendUnauthorized(AsyncWebServerRequest* request);

// Convenience: returns true when authorized, otherwise sends 401 and returns false.
bool apiRequireAuth(AsyncWebServerRequest* request);
