#include "ApiAuth.h"

static const SettingsManager* g_settings = nullptr;

void apiAuthInit(const SettingsManager* settings)
{
    g_settings = settings;
}

// Constant-time comparison (does not leak the position of the first mismatch)
static bool constTimeEquals(const char* a, size_t la, const char* b, size_t lb)
{
    size_t n = (la > lb) ? la : lb;
    uint8_t diff = (uint8_t)(la != lb);
    for (size_t i = 0; i < n; i++) {
        uint8_t ca = (i < la) ? (uint8_t)a[i] : 0;
        uint8_t cb = (i < lb) ? (uint8_t)b[i] : 0;
        diff |= (uint8_t)(ca ^ cb);
    }
    return diff == 0;
}

bool apiAuthorized(AsyncWebServerRequest* request)
{
    if (!g_settings) return false;   // not initialised: fail closed
    const char* key = g_settings->hardware().api_key;
    size_t keyLen = strlen(key);
    if (keyLen == 0) return true;

    // Header (case-insensitive name lookup is done by the library)
    const AsyncWebHeader* h = request->getHeader("X-Api-Key");
    if (h) {
        const String& v = h->value();
        if (constTimeEquals(v.c_str(), v.length(), key, keyLen)) return true;
    }

    // Query / form parameter "apikey" (name compared case-insensitively)
    int n = request->params();
    for (int i = 0; i < n; i++) {
        const AsyncWebParameter* p = request->getParam(i);
        if (p && p->name().equalsIgnoreCase("apikey")) {
            const String& v = p->value();
            if (constTimeEquals(v.c_str(), v.length(), key, keyLen)) return true;
        }
    }
    return false;
}

void apiSendUnauthorized(AsyncWebServerRequest* request)
{
    request->send(401, "application/json", F("{\"error\":\"api key required\"}"));
}

bool apiRequireAuth(AsyncWebServerRequest* request)
{
    if (apiAuthorized(request)) return true;
    apiSendUnauthorized(request);
    return false;
}
