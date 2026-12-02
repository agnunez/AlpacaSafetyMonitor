#include "OTAHandler.h"
#include "ApiAuth.h"
#include <SPIFFS.h>
#include <Ticker.h>

// ESP32 firmware magic byte
static constexpr uint8_t ESP32_MAGIC_BYTE = 0xE9;

// Ticker for delayed restart after OTA
static Ticker restartTicker;

static void doRestart()
{
    Serial.println(F("# OTAHandler: Restarting..."));
    ESP.restart();
}

// State of the (single) upload in progress. Only one upload at a time is accepted.
namespace {
struct UploadState {
    const AsyncWebServerRequest* owner = nullptr;   // request that owns the state
    bool started = false;        // Update.begin() succeeded and the update is still open
    bool finished = false;       // Update.end(true) succeeded
    int  code = 0;               // != 0: failure HTTP status
    char msg[96] = {0};
};
UploadState g_up;
const AsyncWebServerRequest* g_refused = nullptr;   // request refused because another update runs

void failUpload(int code, const char* msg)
{
    if (g_up.code == 0) {
        g_up.code = code;
        strlcpy(g_up.msg, msg, sizeof(g_up.msg));
    }
    if (g_up.started && !g_up.finished) Update.abort();
    g_up.started = false;
}

bool isHex32(const String& s)
{
    if (s.length() != 32) return false;
    for (size_t i = 0; i < 32; i++) if (!isxdigit((unsigned char)s[i])) return false;
    return true;
}
}


// ---- Preserve /config.json and /settings.json across a filesystem image update ----
namespace {
constexpr size_t kKeepMax = 16384;                       // files larger than this are not preserved
const char* const kKeepFiles[2] = {"/config.json", "/settings.json"};
String g_keep[2];
bool   g_keepValid[2] = {false, false};

void saveKeepFiles()
{
    for (int i = 0; i < 2; i++) {
        g_keep[i] = "";
        g_keepValid[i] = false;
        File f = SPIFFS.open(kKeepFiles[i], FILE_READ);
        if (!f) continue;
        size_t sz = f.size();
        if (sz == 0 || sz > kKeepMax) {
            Serial.printf("# OTAHandler: %s not preserved (size %u)\n", kKeepFiles[i], (unsigned)sz);
            f.close();
            continue;
        }
        g_keep[i].reserve(sz);
        while (f.available()) g_keep[i] += (char)f.read();
        f.close();
        g_keepValid[i] = (g_keep[i].length() == sz);
    }
}

// Atomic: write <name>.tmp, re-read and compare, remove old, rename
bool writeFileAtomic(const char* path, const String& content)
{
    String tmp = path;
    tmp.replace(".json", ".tmp");
    File f = SPIFFS.open(tmp, FILE_WRITE);
    if (!f) return false;
    size_t w = f.print(content);
    f.close();
    bool ok = (w == content.length());
    if (ok) {
        File r = SPIFFS.open(tmp, FILE_READ);
        ok = r && r.size() == content.length();
        size_t i = 0;
        while (ok && r.available() && i < content.length()) ok = ((char)r.read() == content[i++]);
        ok = ok && (i == content.length());
        if (r) r.close();
    }
    if (!ok) { SPIFFS.remove(tmp); return false; }
    SPIFFS.remove(path);
    return SPIFFS.rename(tmp, path);
}

// Assumes SPIFFS is mounted. Failure is logged only (device then runs on defaults + banner).
void restoreKeepFiles()
{
    for (int i = 0; i < 2; i++) {
        if (!g_keepValid[i]) continue;
        if (writeFileAtomic(kKeepFiles[i], g_keep[i])) Serial.printf("# OTAHandler: restored %s\n", kKeepFiles[i]);
        else Serial.printf("# OTAHandler: WARNING could not restore %s\n", kKeepFiles[i]);
        g_keep[i] = "";
        g_keepValid[i] = false;
    }
}
}

void OTAHandler::registerEndpoints(AsyncWebServer* server, std::function<bool()> roofMoving)
{
    // GET /api/ota/version - return current firmware version
    server->on("/api/ota/version", HTTP_GET, [](AsyncWebServerRequest* request) {
        char json[64];
        snprintf(json, sizeof(json), "{\"version\":\"%s\"}", FW_VERSION);
        request->send(200, "application/json", json);
    });

    // One implementation for both images
    auto makeRoute = [this, server, roofMoving](const char* url, bool fs) {
        server->on(url, HTTP_POST,
            // Request handler (called when the upload completes)
            [this, fs](AsyncWebServerRequest* request) {
                if (!apiRequireAuth(request)) {
                    // 401 / 429 already sent. If this request had started an update, it was aborted.
                    if (g_up.owner == request) { if (g_up.started) Update.abort(); g_up = UploadState(); _busy = false; }
                    return;
                }
                if (g_refused == request) {
                    g_refused = nullptr;
                    request->send(409, "application/json", "{\"success\":false,\"error\":\"another update is in progress\"}");
                    return;
                }
                bool mine = (g_up.owner == request);
                int  code = mine ? g_up.code : 400;
                bool ok   = mine && code == 0 && g_up.finished && !Update.hasError();
                if (ok) {
                    request->send(200, "application/json",
                                  fs ? "{\"success\":true,\"message\":\"Filesystem updated, restarting...\"}"
                                     : "{\"success\":true,\"message\":\"Update successful, restarting...\"}");
                    g_up = UploadState();
                    // Schedule restart after 1 second to allow the response to be sent.
                    // _busy stays set until the reboot.
                    restartTicker.once_ms(1000, doRestart);
                    return;
                }

                char body[200];
                if (!mine) {
                    snprintf(body, sizeof(body), "{\"success\":false,\"error\":\"no image received\"}");
                } else if (code != 0) {
                    snprintf(body, sizeof(body), "{\"success\":false,\"error\":\"%s\"}", g_up.msg);
                } else {
                    code = 500;
                    snprintf(body, sizeof(body), "{\"success\":false,\"error\":\"Update failed: %s\"}", Update.errorString());
                }
                _busy = false;
                if (fs && mine) {                         // remount after a failed filesystem update
                    SPIFFS.begin(true);
                    restoreKeepFiles();
                }
                if (mine) g_up = UploadState();
                request->send(code, "application/json", body);
            },
            // Upload handler (called for each chunk)
            [this, roofMoving, fs](AsyncWebServerRequest* request, const String& filename, size_t index,
                                   uint8_t* data, size_t len, bool final) {
                if (index == 0) {
                    // Unauthorized uploads never reach Update.begin(); the request handler answers 401/429
                    if (_busy) {
                        // Another update owns the state: refuse this one (answered with 409)
                        Serial.println(F("# OTAHandler: refused, another update is in progress"));
                        g_refused = request;
                        return;
                    }
                    g_up = UploadState();
                    UploadState& st = g_up;
                    st.owner = request;
                    if (!apiAuthorized(request)) { st.code = 401; strlcpy(st.msg, "api key required", sizeof(st.msg)); return; }
                    if (roofMoving && roofMoving()) { failUpload(409, "roof is moving, OTA refused"); return; }

                    String md5 = "";
                    if (const AsyncWebHeader* h = request->getHeader("X-Update-MD5")) md5 = h->value();
                    Serial.printf("# OTAHandler: %s upload started: '%s'\n", fs ? "filesystem" : "firmware", filename.c_str());

                    _busy = true;
                    if (fs) {
                        saveKeepFiles();         // settings survive the image replacement
                        SPIFFS.end();            // unmount before the partition is overwritten
                    }
                    // Begin FIRST (size unknown: the multipart content length includes boundaries)
                    bool began = fs ? Update.begin(UPDATE_SIZE_UNKNOWN, U_SPIFFS) : Update.begin(UPDATE_SIZE_UNKNOWN);
                    if (!began) {
                        char m[96];
                        snprintf(m, sizeof(m), "Update.begin failed: %s", Update.errorString());
                        failUpload(500, m);
                        return;
                    }
                    st.started = true;

                    if (len == 0) { failUpload(400, "empty upload"); return; }
                    if (!fs && data[0] != ESP32_MAGIC_BYTE) {
                        Serial.printf("# OTAHandler: Invalid magic byte 0x%02X (expected 0x%02X)\n", data[0], ESP32_MAGIC_BYTE);
                        failUpload(400, "not an ESP32 firmware image (bad magic byte)");
                        return;
                    }
                    if (md5.length()) {
                        if (!isHex32(md5) || !Update.setMD5(md5.c_str())) {
                            failUpload(400, "invalid X-Update-MD5 (need 32 hex characters)");
                            return;
                        }
                    }
                }

                if (g_refused == request || g_up.owner != request || g_up.code != 0 || !g_up.started) return;   // failed / rejected: drain

                // Stream data to the Update library
                if (len && Update.write(data, len) != len) {
                    Serial.printf("# OTAHandler: Write failed: %s\n", Update.errorString());
                    failUpload(500, "flash write failed");
                    return;
                }

                if (final) {
                    if (Update.end(true)) {
                        g_up.finished = true;
                        g_up.started = false;
                        if (fs) {
                            // New image is in place: remount and put the saved files back
                            SPIFFS.end();
                            if (SPIFFS.begin(false)) restoreKeepFiles();
                            else Serial.println(F("# OTAHandler: WARNING SPIFFS remount failed, settings not restored"));
                        }
                        Serial.printf("# OTAHandler: Upload complete, %u bytes\n", (unsigned)(index + len));
                    } else {
                        Serial.printf("# OTAHandler: Update.end() failed: %s\n", Update.errorString());
                        bool md5err = (Update.getError() == UPDATE_ERROR_MD5);
                        char m[96];
                        snprintf(m, sizeof(m), "Update failed: %s", Update.errorString());
                        g_up.started = false;       // Update.end() already cleaned up
                        failUpload(md5err ? 400 : 500, m);
                    }
                }
            });
    };

    makeRoute("/api/ota/upload", false);
    makeRoute("/api/ota/fs", true);
}

const char* OTAHandler::currentVersion() const
{
    return FW_VERSION;
}
