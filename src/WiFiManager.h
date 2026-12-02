#pragma once

#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <ESPAsyncWebServer.h>
#include "SettingsManager.h"
#include "Config.h"

// Non-blocking WiFi timing / setup-AP tunables (candidates to become configurable)
static constexpr unsigned long WIFI_BACKOFF_MIN_MS   = 5000;     // reconnect backoff start
static constexpr unsigned long WIFI_BACKOFF_MAX_MS   = 60000;    // reconnect backoff cap
static constexpr unsigned long WIFI_AP_RETRY_MS      = 300000;   // AP mode: retry stored networks every 5 min
static constexpr unsigned long WIFI_AP_POSTPONE_MS   = 30000;    // AP mode: postpone retry while a client is on the AP
static constexpr unsigned long WIFI_AP_SHUTDOWN_MS   = 60000;    // AP kept this long after STA connect (if no clients)
// The setup-AP password is a runtime secret (SettingsManager: hardware().ap_password, "" = open AP)
static constexpr const char*   WIFI_AP_IP            = "192.168.4.1";

enum class WiFiState {
    DISCONNECTED,
    CONNECTING,
    CONNECTED,
    AP_MODE
};

class WiFiManagerCustom {
public:
    explicit WiFiManagerCustom(SettingsManager& settings);

    void begin();
    void loop();

    void startCaptivePortal();
    void stopCaptivePortal();

    void registerEndpoints(AsyncWebServer* server);

    // Replaces the cached credential list (after a settings import wrote it to NVS)
    void replaceCredentials(const WiFiCredential* creds, uint8_t count);

    bool isConnected() const;
    WiFiState getState() const;
    IPAddress getIP() const;

private:
    SettingsManager& _settings;
    DNSServer _dnsServer;
    WiFiState _state;

    WiFiCredential _creds[MAX_WIFI_NETWORKS];
    uint8_t _credCount;

    // Boot button long-press detection
    unsigned long _buttonPressStart;
    bool _buttonWasPressed;

    // Reconnect timing
    unsigned long _lastReconnectAttempt;

    // LED blinking
    unsigned long _lastLedToggle;
    bool _ledOn;

    // Deferred AP start (POST /api/wifi/ap sets it, loop() executes it)
    volatile bool _pendingStartAp = false;

    // Deferred connect (set by POST handler, executed in loop)
    bool _pendingConnect;
    unsigned long _pendingConnectTime;
    char _pendingSsid[33];
    char _pendingPassword[65];

    // Non-blocking state machine internals
    char          _hostnameClean[33];
    uint8_t       _connIdx = 0;
    unsigned long _attemptStart = 0;
    unsigned long _nextRetryAt = 0;
    unsigned long _backoffMs = WIFI_BACKOFF_MIN_MS;
    unsigned long _apRetryAt = 0;
    unsigned long _apStopAt = 0;
    bool _staAttempt = false;     // a WiFi.begin() attempt is in flight
    bool _singleTarget = false;   // attempt only _connIdx (user-requested connect)
    bool _bootPass = false;       // first pass after boot (failure -> AP mode)
    bool _apRunning = false;      // setup AP is up
    bool _apForced = false;       // AP forced by button: no STA retries / no auto shutdown

    void _applyHostname();
    void _startAttempt(uint8_t idx);
    void _attemptTimedOut();
    void _onConnected();
    void _stopAp();
    void _addCredential(const char* ssid, const char* password);
    void _sortCredentialsByPriority();
    void _updateLed();
    void _setupMdns();
};
