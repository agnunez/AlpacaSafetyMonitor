#include "ApiAuth.h"
#include "AuthThrottle.h"

static SettingsManager* g_settings = nullptr;
static settingscore::AuthThrottle g_throttle(5, 60000, 30000);

void apiAuthInit(SettingsManager* settings)
{
    g_settings = settings;
}

// true if the request carries a key whose digest matches the stored one
static bool keyMatches(AsyncWebServerRequest* request)
{
    // Header (case-insensitive name lookup is done by the library)
    const AsyncWebHeader* h = request->getHeader("X-Api-Key");
    if (h) {
        const String& v = h->value();
        if (g_settings->verifyApiKey(v.c_str(), v.length())) return true;
    }

    // Query / form parameter "apikey" (name compared case-insensitively)
    int n = request->params();
    for (int i = 0; i < n; i++) {
        const AsyncWebParameter* p = request->getParam(i);
        if (p && p->name().equalsIgnoreCase("apikey")) {
            const String& v = p->value();
            if (g_settings->verifyApiKey(v.c_str(), v.length())) return true;
        }
    }
    return false;
}

bool apiAuthorized(AsyncWebServerRequest* request)
{
    if (!g_settings) return false;   // not initialised: fail closed
    if (!g_settings->apiKeySet()) return true;
    if (g_throttle.locked(millis())) return false;
    return keyMatches(request);
}

void apiSendUnauthorized(AsyncWebServerRequest* request)
{
    request->send(401, "application/json", F("{\"error\":\"api key required\"}"));
}

bool apiRequireAuth(AsyncWebServerRequest* request)
{
    if (!g_settings) { apiSendUnauthorized(request); return false; }
    if (!g_settings->apiKeySet()) return true;

    uint32_t now = millis();
    if (g_throttle.locked(now)) {
        char body[96];
        uint32_t secs = (g_throttle.retryAfterMs(now) + 999) / 1000;
        snprintf(body, sizeof(body), "{\"error\":\"too many failed attempts\",\"retry_after_s\":%u}", (unsigned)secs);
        AsyncWebServerResponse* r = request->beginResponse(429, "application/json", body);
        char ra[12];
        snprintf(ra, sizeof(ra), "%u", (unsigned)secs);
        r->addHeader("Retry-After", ra);
        request->send(r);
        return false;
    }
    if (keyMatches(request)) {
        g_throttle.recordSuccess();
        return true;
    }
    if (g_throttle.recordFailure(now)) Serial.println(F("# ApiAuth: too many failed attempts, authentication locked for 30 s"));
    apiSendUnauthorized(request);
    return false;
}
