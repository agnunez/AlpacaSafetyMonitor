#include "WiFiManager.h"
#include "ApiAuth.h"
#include <ArduinoJson.h>
#include <esp_wifi.h>

// Non-blocking WiFi state machine.
//   begin()  : load networks, start first WiFi.begin(), return immediately.
//   loop()   : CONNECTING (poll, per-network timeout) -> CONNECTED
//              CONNECTED lost -> DISCONNECTED (backoff 5 s .. 60 s) -> CONNECTING
//              first full pass failed at boot -> AP_MODE (setup AP, STA retried every 5 min)
// No delay() and no wait loops anywhere in these paths.

WiFiManagerCustom::WiFiManagerCustom(SettingsManager& settings)
    : _settings(settings)
    , _state(WiFiState::DISCONNECTED)
    , _credCount(0)
    , _buttonPressStart(0)
    , _buttonWasPressed(false)
    , _lastReconnectAttempt(0)
    , _lastLedToggle(0)
    , _ledOn(false)
    , _pendingConnect(false)
    , _pendingConnectTime(0)
{
    memset(_pendingSsid, 0, sizeof(_pendingSsid));
    memset(_pendingPassword, 0, sizeof(_pendingPassword));
    memset(_hostnameClean, 0, sizeof(_hostnameClean));
}

// DNS host names may not contain '_' -- sanitize for WiFi.setHostname()/mDNS
// (the stored setting value is untouched; the AP SSID keeps the raw value).
void WiFiManagerCustom::_applyHostname()
{
    strlcpy(_hostnameClean, _settings.hardware().hostname, sizeof(_hostnameClean));
    for (char* p = _hostnameClean; *p; ++p) {
        if (*p == '_') *p = '-';
    }
    if (_hostnameClean[0] == '\0') strlcpy(_hostnameClean, "alpaca-esp32", sizeof(_hostnameClean));
    WiFi.setHostname(_hostnameClean);
}

void WiFiManagerCustom::begin()
{
    // Configure LED pin
    int8_t ledPin = _settings.hardware().wifi_led_pin;
    if (ledPin >= 0) {
        pinMode(ledPin, OUTPUT);
        digitalWrite(ledPin, LOW);
    }

    // Configure boot button pin
    pinMode(WIFI_BOOT_BUTTON_PIN, INPUT_PULLUP);

    // Load WiFi credentials from NVS
    _settings.loadWiFiCredentials(_creds, _credCount);
    _sortCredentialsByPriority();

    WiFi.persistent(false);          // do not rewrite flash on every WiFi.begin()
    _applyHostname();                // must precede WiFi.mode()

    if (_credCount == 0) {
        Serial.println(F("# WiFiManager: No stored credentials, starting AP mode"));
        startCaptivePortal();
        return;
    }

    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);    // we handle reconnect ourselves
    _bootPass = true;
    _backoffMs = WIFI_BACKOFF_MIN_MS;
    _startAttempt(0);                // returns immediately; loop() polls the result
}

// Start (non-blocking) connection attempt to stored network idx.
void WiFiManagerCustom::_startAttempt(uint8_t idx)
{
    if (idx >= _credCount) return;
    _connIdx = idx;
    _attemptStart = millis();
    _state = (_state == WiFiState::AP_MODE) ? WiFiState::AP_MODE : WiFiState::CONNECTING;
    _staAttempt = true;

    Serial.printf("# WiFiManager: Trying network '%s' (priority %d)\n",
                  _creds[idx].ssid, _creds[idx].priority);
    WiFi.disconnect(false);          // drop any half-open attempt (keeps config, no delay)
    WiFi.begin(_creds[idx].ssid, _creds[idx].password);
}

void WiFiManagerCustom::_onConnected()
{
    _staAttempt = false;
    _singleTarget = false;
    _bootPass = false;
    _backoffMs = WIFI_BACKOFF_MIN_MS;
    Serial.printf("# WiFiManager: Connected to '%s', IP: %s\n",
                  WiFi.SSID().c_str(), WiFi.localIP().toString().c_str());
    _setupMdns();

    if (_apRunning) {
        // Came from AP fallback: keep AP for a grace period, then shut it down if idle
        _apStopAt = millis() + WIFI_AP_SHUTDOWN_MS;
    }
    _state = WiFiState::CONNECTED;
    _updateLed();
}

// An attempt timed out: advance to the next network or finish the pass.
void WiFiManagerCustom::_attemptTimedOut()
{
    Serial.printf("# WiFiManager: Timeout connecting to '%s' (status=%d)\n",
                  (_connIdx < _credCount) ? _creds[_connIdx].ssid : "?", (int)WiFi.status());

    if (!_singleTarget && (uint8_t)(_connIdx + 1) < _credCount) {
        _startAttempt(_connIdx + 1);
        return;
    }

    // Pass finished without success
    _staAttempt = false;
    WiFi.disconnect(false);          // stop STA scanning (it disturbs the AP channel)
    unsigned long now = millis();

    if (_apRunning) {
        // AP fallback: back to plain AP, retry stored networks later
        _state = WiFiState::AP_MODE;
        _apRetryAt = now + WIFI_AP_RETRY_MS;
        _singleTarget = false;
        return;
    }

    if (_bootPass) {
        _bootPass = false;
        Serial.println(F("# WiFiManager: All networks failed, starting AP mode"));
        startCaptivePortal();
        return;
    }

    _state = WiFiState::DISCONNECTED;
    _nextRetryAt = now + _backoffMs;
    _backoffMs = (_backoffMs * 2 > WIFI_BACKOFF_MAX_MS) ? WIFI_BACKOFF_MAX_MS : _backoffMs * 2;
}

void WiFiManagerCustom::_stopAp()
{
    _dnsServer.stop();
    WiFi.softAPdisconnect(true);
    _apRunning = false;
    _apForced = false;
    Serial.println(F("# WiFiManager: setup AP shut down"));
}

void WiFiManagerCustom::loop()
{
    unsigned long now = millis();

    // --- Boot button long-press detection (GPIO 0) ---
    bool buttonPressed = (digitalRead(WIFI_BOOT_BUTTON_PIN) == LOW);

    if (buttonPressed && !_buttonWasPressed) {
        _buttonPressStart = now;
        _buttonWasPressed = true;
    } else if (buttonPressed && _buttonWasPressed) {
        if ((now - _buttonPressStart) >= WIFI_LONG_PRESS_MS) {
            if (_state != WiFiState::AP_MODE || !_apForced) {
                Serial.println(F("# WiFiManager: Boot button long press - starting AP mode"));
                startCaptivePortal();
                _apForced = true;    // stay in AP mode until reboot / new connect
            }
            _buttonWasPressed = false;
        }
    } else if (!buttonPressed && _buttonWasPressed) {
        _buttonWasPressed = false;
    }

    // --- Deferred AP start (POST /api/wifi/ap) ---
    if (_pendingStartAp) {
        _pendingStartAp = false;
        if (!_apRunning) {
            Serial.println(F("# WiFiManager: AP mode requested via API"));
            startCaptivePortal();
            _apForced = true;
        }
    }

    // --- Deferred WiFi connect (set by POST /api/wifi/connect) ---
    if (_pendingConnect && now - _pendingConnectTime >= 1500) {
        _pendingConnect = false;

        Serial.printf("# WiFiManager: Deferred connect to '%s' (pass len=%d)\n",
                      _pendingSsid, (int)strlen(_pendingPassword));

        // Save credentials FIRST so they persist even if connect fails
        _addCredential(_pendingSsid, _pendingPassword);
        _sortCredentialsByPriority();

        for (uint8_t i = 0; i < _credCount; i++) {
            if (strcmp(_creds[i].ssid, _pendingSsid) == 0) {
                _singleTarget = true;     // only this network; failure returns to AP mode
                _apForced = false;        // user asked to connect: allow AP to shut down on success
                if (!_apRunning) WiFi.mode(WIFI_STA);
                else             WiFi.mode(WIFI_AP_STA);
                _startAttempt(i);
                break;
            }
        }
    }

    // --- DNS handling while the setup AP is running ---
    if (_apRunning) {
        _dnsServer.processNextRequest();
    }

    switch (_state) {
        case WiFiState::CONNECTING:
            if (WiFi.status() == WL_CONNECTED) {
                _onConnected();
            } else if (now - _attemptStart > WIFI_CONNECT_TIMEOUT_MS) {
                _attemptTimedOut();
            }
            break;

        case WiFiState::CONNECTED:
            if (WiFi.status() != WL_CONNECTED) {
                Serial.println(F("# WiFiManager: Connection lost"));
                _state = WiFiState::DISCONNECTED;
                _backoffMs = WIFI_BACKOFF_MIN_MS;
                _nextRetryAt = now + _backoffMs;
            } else if (_apRunning && !_apForced && (long)(now - _apStopAt) >= 0) {
                if (WiFi.softAPgetStationNum() == 0) {
                    _stopAp();
                } else {
                    _apStopAt = now + WIFI_AP_SHUTDOWN_MS;   // client still using the AP
                }
            }
            break;

        case WiFiState::DISCONNECTED:
            if (_credCount > 0 && (long)(now - _nextRetryAt) >= 0) {
                Serial.println(F("# WiFiManager: Attempting reconnect..."));
                _singleTarget = false;
                _startAttempt(0);
            }
            break;

        case WiFiState::AP_MODE:
            if (_staAttempt) {
                if (WiFi.status() == WL_CONNECTED) {
                    _onConnected();
                } else if (!_singleTarget && WiFi.softAPgetStationNum() > 0) {
                    // A client joined the AP: abort background STA attempt
                    _staAttempt = false;
                    WiFi.disconnect(false);
                    _apRetryAt = now + WIFI_AP_POSTPONE_MS;
                } else if (now - _attemptStart > WIFI_CONNECT_TIMEOUT_MS) {
                    _attemptTimedOut();
                }
            } else if (WiFi.status() == WL_CONNECTED) {
                // Forced AP while STA stays up (button long-press): keep reporting AP mode
            } else if (!_apForced && _credCount > 0 && (long)(now - _apRetryAt) >= 0) {
                if (WiFi.softAPgetStationNum() > 0) {
                    _apRetryAt = now + WIFI_AP_POSTPONE_MS;   // do not disturb a configuring user
                } else {
                    Serial.println(F("# WiFiManager: AP mode - retrying stored networks"));
                    _singleTarget = false;
                    _startAttempt(0);
                }
            }
            break;
    }

    // --- LED update ---
    _updateLed();
}

void WiFiManagerCustom::startCaptivePortal()
{
    WiFi.mode(WIFI_AP_STA);
    WiFi.setAutoReconnect(false);
    const char* apPass = _settings.hardware().ap_password;   // "" = open AP
    if (strlen(apPass) >= 8) {
        WiFi.softAP(_settings.hardware().hostname, apPass);
    } else {
        WiFi.softAP(_settings.hardware().hostname);
    }
    Serial.printf("# WiFiManager: AP started, SSID: '%s' (%s), IP: %s\n",
                  _settings.hardware().hostname, strlen(apPass) >= 8 ? "WPA2" : "OPEN", WIFI_AP_IP);

    _dnsServer.start(53, "*", IPAddress(192, 168, 4, 1));

    _apRunning = true;
    _staAttempt = false;
    _singleTarget = false;
    _apRetryAt = millis() + WIFI_AP_RETRY_MS;
    _state = WiFiState::AP_MODE;
    _updateLed();
}

void WiFiManagerCustom::stopCaptivePortal()
{
    _stopAp();
    WiFi.mode(WIFI_STA);
    if (WiFi.status() == WL_CONNECTED) {
        _state = WiFiState::CONNECTED;
    } else {
        _state = WiFiState::DISCONNECTED;
        _backoffMs = WIFI_BACKOFF_MIN_MS;
        _nextRetryAt = millis();
    }
    Serial.println(F("# WiFiManager: Captive portal stopped"));
}

void WiFiManagerCustom::replaceCredentials(const WiFiCredential* creds, uint8_t count)
{
    if (count > MAX_WIFI_NETWORKS) count = MAX_WIFI_NETWORKS;
    _credCount = count;
    for (uint8_t i = 0; i < count; i++) _creds[i] = creds[i];
    _sortCredentialsByPriority();
}

// SSID / password limits (WPA2: 8..63 characters, or empty for an open network)
static bool wifiCredentialOk(const char* ssid, const char* password, const char** why)
{
    size_t sl = strlen(ssid), pl = strlen(password);
    if (sl == 0 || sl > 32) { *why = "ssid must be 1..32 characters"; return false; }
    if (pl > 63)            { *why = "password must be at most 63 characters"; return false; }
    if (pl > 0 && pl < 8)   { *why = "password must be empty (open network) or 8..63 characters"; return false; }
    return true;
}

void WiFiManagerCustom::registerEndpoints(AsyncWebServer* server)
{
    // --- Captive portal / root ---
    // "/" always leads to the setup page
    server->on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->redirect("/setup");
    });
    // Connectivity probes of phones / OSes: in AP mode redirect them to the setup page so the
    // captive-portal sheet pops up (the catch-all DNS points every host name to us).
    static const char* const probes[] = {"/generate_204", "/hotspot-detect.html", "/connecttest.txt", "/ncsi.txt"};
    for (const char* uri : probes) {
        server->on(uri, HTTP_GET, [this](AsyncWebServerRequest* request) {
            if (_apRunning) request->redirect(String("http://") + WIFI_AP_IP + "/setup");
            else request->send(404, "text/plain", "Not found");
        });
    }

    // POST /api/wifi/ap - start the setup access point (auth required; started from loop())
    server->on("/api/wifi/ap", HTTP_POST, [this](AsyncWebServerRequest* request) {
        if (!apiRequireAuth(request)) return;
        _pendingStartAp = true;
        request->send(200, "application/json", "{\"success\":true,\"message\":\"AP mode starting\"}");
    });

    // GET /api/wifi/scan - scan for available networks (non-blocking)
    server->on("/api/wifi/scan", HTTP_GET, [this](AsyncWebServerRequest* request) {
        int n = WiFi.scanComplete();

        if (n == WIFI_SCAN_FAILED) {
            WiFi.scanNetworks(true);  // async
            request->send(200, "application/json", "{\"networks\":[],\"scanning\":true}");
            return;
        }

        if (n == WIFI_SCAN_RUNNING) {
            request->send(200, "application/json", "{\"networks\":[],\"scanning\":true}");
            return;
        }

        DynamicJsonDocument doc(2048);
        JsonObject root = doc.to<JsonObject>();
        JsonArray arr = root.createNestedArray("networks");

        for (int i = 0; i < n; i++) {
            JsonObject net = arr.createNestedObject();
            net["ssid"] = WiFi.SSID(i);
            net["rssi"] = WiFi.RSSI(i);
            net["open"] = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
        }
        root["scanning"] = false;
        WiFi.scanDelete();

        String output;
        serializeJson(doc, output);
        request->send(200, "application/json", output);
    });

    // GET /api/wifi/status
    server->on("/api/wifi/status", HTTP_GET, [this](AsyncWebServerRequest* request) {
        DynamicJsonDocument doc(512);
        const char* stateStr = "unknown";
        switch (_state) {
            case WiFiState::DISCONNECTED: stateStr = "disconnected"; break;
            case WiFiState::CONNECTING:   stateStr = "connecting"; break;
            case WiFiState::CONNECTED:    stateStr = "connected"; break;
            case WiFiState::AP_MODE:      stateStr = "ap_mode"; break;
        }
        doc["state"] = stateStr;
        doc["ssid"] = WiFi.SSID();
        doc["ip"] = (_state == WiFiState::AP_MODE)
            ? WiFi.softAPIP().toString()
            : WiFi.localIP().toString();
        doc["rssi"] = WiFi.RSSI();
        doc["hostname"] = String(_settings.snapshot().hardware.hostname);   // copy: consistent, no dangling pointer

        String output;
        serializeJson(doc, output);
        request->send(200, "application/json", output);
    });

    // GET /api/wifi/networks - stored networks (no passwords)
    server->on("/api/wifi/networks", HTTP_GET, [this](AsyncWebServerRequest* request) {
        // Use cached credentials to avoid NVS reads on every request
        DynamicJsonDocument doc(1024);
        JsonArray arr = doc.to<JsonArray>();
        for (uint8_t i = 0; i < _credCount; i++) {
            JsonObject net = arr.createNestedObject();
            net["ssid"] = _creds[i].ssid;
            net["priority"] = _creds[i].priority;
        }

        String output;
        serializeJson(doc, output);
        request->send(200, "application/json", output);
    });

    // POST /api/wifi/connect - schedule connection (non-blocking)
    server->on("/api/wifi/connect", HTTP_POST,
        [](AsyncWebServerRequest* request) {
            // Response sent from body handler
        },
        nullptr,
        [this](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
            if (!apiRequireAuth(request)) return;
            // Guard: ignore if a connect is already pending
            if (_pendingConnect) {
                request->send(200, "application/json",
                    "{\"success\":true,\"message\":\"Connection already in progress\"}");
                return;
            }

            DynamicJsonDocument doc(512);
            DeserializationError err = deserializeJson(doc, data, len);
            if (err) {
                Serial.printf("# WiFiManager: JSON parse error: %s\n", err.c_str());
                request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
                return;
            }

            const char* ssid = doc["ssid"];
            const char* password = doc["password"] | "";

            if (!ssid || strlen(ssid) == 0) {
                request->send(400, "application/json", "{\"error\":\"SSID required\"}");
                return;
            }
            const char* why = nullptr;
            if (!wifiCredentialOk(ssid, password, &why)) {
                DynamicJsonDocument e(192);
                e["error"] = why;
                String out; serializeJson(e, out);
                request->send(400, "application/json", out);
                return;
            }

            Serial.printf("# WiFiManager: Connect scheduled for '%s' (pass len=%d)\n",
                          ssid, (int)strlen(password));

            strlcpy(_pendingSsid, ssid, sizeof(_pendingSsid));
            strlcpy(_pendingPassword, password, sizeof(_pendingPassword));
            _pendingConnect = true;
            _pendingConnectTime = millis();

            request->send(200, "application/json", "{\"success\":true,\"message\":\"Connecting...\"}");
        });

    // POST /api/wifi/networks - save network list
    server->on("/api/wifi/networks", HTTP_POST,
        [](AsyncWebServerRequest* request) {},
        nullptr,
        [this](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
            if (!apiRequireAuth(request)) return;
            DynamicJsonDocument doc(1024);
            DeserializationError err = deserializeJson(doc, data, len);
            if (err) {
                request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
                return;
            }

            JsonArray arr = doc.as<JsonArray>();
            if (arr.isNull()) {
                request->send(400, "application/json", "{\"error\":\"Expected JSON array\"}");
                return;
            }

            WiFiCredential creds[MAX_WIFI_NETWORKS];
            uint8_t count = 0;
            for (JsonObject net : arr) {
                if (count >= MAX_WIFI_NETWORKS) break;
                const char* why = nullptr;
                if (!wifiCredentialOk(net["ssid"] | "", net["password"] | "", &why)) {
                    DynamicJsonDocument e(192);
                    e["error"] = why;
                    String out; serializeJson(e, out);
                    request->send(400, "application/json", out);
                    return;
                }
                strlcpy(creds[count].ssid, net["ssid"] | "", sizeof(creds[count].ssid));
                strlcpy(creds[count].password, net["password"] | "", sizeof(creds[count].password));
                creds[count].priority = net["priority"] | (int8_t)count;
                count++;
            }

            _settings.saveWiFiCredentials(creds, count);
            _credCount = count;
            memcpy(_creds, creds, sizeof(creds));
            _sortCredentialsByPriority();

            request->send(200, "application/json", "{\"success\":true}");
        });

    // DELETE /api/wifi/networks - remove a stored network
    server->on("/api/wifi/networks", HTTP_DELETE,
        [](AsyncWebServerRequest* request) {},
        nullptr,
        [this](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
            if (!apiRequireAuth(request)) return;
            DynamicJsonDocument doc(256);
            DeserializationError err = deserializeJson(doc, data, len);
            if (err) {
                request->send(400, "application/json", "{\"error\":\"Invalid JSON\"}");
                return;
            }

            const char* ssidToRemove = doc["ssid"];
            if (!ssidToRemove || strlen(ssidToRemove) == 0) {
                request->send(400, "application/json", "{\"error\":\"SSID required\"}");
                return;
            }

            WiFiCredential updated[MAX_WIFI_NETWORKS];
            uint8_t newCount = 0;
            bool found = false;

            for (uint8_t i = 0; i < _credCount; i++) {
                if (strcmp(_creds[i].ssid, ssidToRemove) == 0) {
                    found = true;
                    continue;
                }
                updated[newCount++] = _creds[i];
            }

            if (!found) {
                request->send(404, "application/json", "{\"error\":\"Network not found\"}");
                return;
            }

            _settings.saveWiFiCredentials(updated, newCount);
            _credCount = newCount;
            memcpy(_creds, updated, sizeof(updated));
            _sortCredentialsByPriority();

            request->send(200, "application/json", "{\"success\":true}");
        });
}

bool WiFiManagerCustom::isConnected() const
{
    return _state == WiFiState::CONNECTED && WiFi.status() == WL_CONNECTED;
}

WiFiState WiFiManagerCustom::getState() const
{
    return _state;
}

IPAddress WiFiManagerCustom::getIP() const
{
    if (_state == WiFiState::AP_MODE) {
        return WiFi.softAPIP();
    }
    return WiFi.localIP();
}

void WiFiManagerCustom::_addCredential(const char* ssid, const char* password)
{
    // Check if SSID already exists, update password if so
    for (uint8_t i = 0; i < _credCount; i++) {
        if (strcmp(_creds[i].ssid, ssid) == 0) {
            strlcpy(_creds[i].password, password, sizeof(_creds[i].password));
            _settings.saveWiFiCredentials(_creds, _credCount);
            Serial.printf("# WiFiManager: Updated credentials for '%s'\n", ssid);
            return;
        }
    }

    // Add new credential
    if (_credCount < MAX_WIFI_NETWORKS) {
        strlcpy(_creds[_credCount].ssid, ssid, sizeof(_creds[_credCount].ssid));
        strlcpy(_creds[_credCount].password, password, sizeof(_creds[_credCount].password));
        _creds[_credCount].priority = _credCount;
        _credCount++;
    } else {
        uint8_t slot = MAX_WIFI_NETWORKS - 1;
        strlcpy(_creds[slot].ssid, ssid, sizeof(_creds[slot].ssid));
        strlcpy(_creds[slot].password, password, sizeof(_creds[slot].password));
        _creds[slot].priority = slot;
    }

    _settings.saveWiFiCredentials(_creds, _credCount);
    Serial.printf("# WiFiManager: Saved credentials for '%s' (total: %d)\n", ssid, _credCount);
}

void WiFiManagerCustom::_sortCredentialsByPriority()
{
    for (uint8_t i = 1; i < _credCount; i++) {
        WiFiCredential key = _creds[i];
        int8_t j = i - 1;
        while (j >= 0 && _creds[j].priority > key.priority) {
            _creds[j + 1] = _creds[j];
            j--;
        }
        _creds[j + 1] = key;
    }
}

void WiFiManagerCustom::_updateLed()
{
    int8_t ledPin = _settings.hardware().wifi_led_pin;
    if (ledPin < 0) return;

    switch (_state) {
        case WiFiState::CONNECTED:
            digitalWrite(ledPin, HIGH);
            _ledOn = true;
            break;

        case WiFiState::AP_MODE: {
            unsigned long now = millis();
            if (now - _lastLedToggle >= 200) {
                _lastLedToggle = now;
                _ledOn = !_ledOn;
                digitalWrite(ledPin, _ledOn ? HIGH : LOW);
            }
            break;
        }

        case WiFiState::CONNECTING: {
            unsigned long now = millis();
            if (now - _lastLedToggle >= 500) {
                _lastLedToggle = now;
                _ledOn = !_ledOn;
                digitalWrite(ledPin, _ledOn ? HIGH : LOW);
            }
            break;
        }

        case WiFiState::DISCONNECTED:
        default:
            digitalWrite(ledPin, LOW);
            _ledOn = false;
            break;
    }
}

void WiFiManagerCustom::_setupMdns()
{
    MDNS.end();
    if (MDNS.begin(_hostnameClean)) {
        Serial.printf("# WiFiManager: mDNS started as '%s.local'\n", _hostnameClean);
    } else {
        Serial.println(F("# WiFiManager: mDNS start failed"));
    }
}
