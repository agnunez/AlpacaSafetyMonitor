#pragma once
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include "SettingsManager.h"

// API key protection for configuration / mutating endpoints.
// No key configured = open access (backwards compatible; the web UI shows a warning).
// Only a SHA-256 digest of the key is stored (NVS); digests are compared in constant time.
// Failed attempts are rate limited: 5 failures within 60 s (from any client) lock authentication
// for 30 s, answered with HTTP 429 + Retry-After.

// Must be called once at startup.
void apiAuthInit(SettingsManager* settings);

// Side-effect free check: true if no key is configured, or the request carries the right key in
// the X-Api-Key header or in an "apikey" query/form parameter (names case-insensitive) and the
// throttle is not locked. Does not count failures (safe to call per upload chunk).
bool apiAuthorized(AsyncWebServerRequest* request);

// Sends 401 {"error":"api key required"}
void apiSendUnauthorized(AsyncWebServerRequest* request);

// Returns true when authorized. Otherwise counts the failure, sends 401 (or 429 while locked
// out) and returns false.
bool apiRequireAuth(AsyncWebServerRequest* request);
