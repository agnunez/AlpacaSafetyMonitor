#pragma once
// ======================================================================================
// STORAGE MODEL (schema version 2)
//
//  /config.json  (SPIFFS)  ALL application settings, no secrets:
//      "schema_version": 2, "hardware", "safety", "mqtt", "dome" (driver, pins, timing).
//      Saved atomically: written to /config.tmp, re-read and parsed, then the old file is
//      removed and the temp file renamed. On boot a missing config.json with a valid
//      config.tmp is recovered. An unparsable config.json is kept as /config.bad.json, the
//      defaults are used and /api/hardware reports "config_recovered": true.
//      SPIFFS is only written from loop() context: HTTP handlers call requestSave() and
//      service() (called from loop()) performs the write. The few writes made during
//      setup() (migration / recovery) run before the web server exists.
//
//  NVS  (flash key/value store)  secrets + identity only:
//      namespace "wifi": stored WiFi networks (SSID, password, priority)
//      namespace "sec" : "apihash" SHA-256 of the API key (the key itself is never stored),
//                        "mqttpw" MQTT password, "appw" setup-AP password ("" = open AP)
//      namespace "dome": "uid" dome unique id (identity, never imported/exported as setting)
//                        and "state" last roof state (boot hint).
//                        The old v1 dome keys of this namespace are only read once as a
//                        migration fallback and removed after /config.json v2 is verified.
//
//  /settings.json (SPIFFS, Alpaca library)  ONLY Alpaca server name/location/ports and the
//      device names/descriptions. Nothing safety related is read from it.
//
//  Migration v1 -> v2 (on boot, see settingscore::migrateV1ToV2): a config.json without
//  "schema_version" is read, the dome section falls back to the old NVS keys when absent,
//  secrets found in the file (mqtt password, api key) are moved to NVS, then config.json v2
//  is written without secrets. A v1 device keeps an OPEN setup AP (no password).
// ======================================================================================
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <SPIFFS.h>
#include "Config.h"
#include "SettingsTypes.h"
#include "SettingsValidator.h"
#include <string>
#include <vector>

struct WiFiCredential {
    char ssid[33];
    char password[65];
    int8_t priority;  // 0 = highest
};

// Secrets arriving with a request that are not part of the Settings struct
struct SecretInput {
    bool apiKeyPresent = false;     // "api_key" present: "" clears, otherwise sets
    char apiKey[65] = {0};
};

// A fully parsed + candidate settings import (nothing applied yet)
struct ImportPlan {
    Settings        cand;
    SecretInput     secrets;
    WiFiCredential  wifi[MAX_WIFI_NETWORKS];
    uint8_t         wifiCount = 0;
    bool            wifiPresent = false;
};

class SettingsManager {
public:
    bool begin();

    // ---- WiFi credentials (NVS) ----
    bool loadWiFiCredentials(WiFiCredential* creds, uint8_t& count);
    bool saveWiFiCredentials(const WiFiCredential* creds, uint8_t count);

    // ---- Persistence ----
    // Handlers (AsyncTCP context) only mark a save; loop() performs the SPIFFS/NVS writes.
    void requestSave() { _savePending = true; }
    bool savePending() const { return _savePending || _secretsDirty || _hasPending; }
    void service();                 // call from loop(): performs the deferred SPIFFS/NVS writes
    bool saveNow();                 // config.json atomic write (setup()/loop() context only)
    bool saveDomeStateToNVS(uint8_t state);

    // ---- Candidate handling (validate everything first, apply all-or-nothing) ----
    // Consistent copy of the settings (safe from any task). While a committed candidate has not
    // been applied yet by loop() the copy is that candidate ("latest intended state"), so a
    // handler that does snapshot -> modify -> commit never works on stale data.
    Settings snapshot() const;
    // Validates the candidate (all sections, cross-section conflicts, secrets)
    static void validateCandidate(const Settings& cand, const SecretInput* sec,
                                  settingscore::ValidationResult& vr);
    // Hands a validated candidate (+ secrets) over to loop(); callable from any task. Nothing in
    // the live settings changes here: loop() applies it with applyPending(). A newer commit
    // replaces a candidate that was not applied yet.
    void commit(const Settings& cand, const SecretInput* sec = nullptr);
    // loop() ONLY (the single writer of the live settings, so loop-context readers that keep
    // const references never see a torn struct). Applies a pending candidate, marks the save
    // and returns true; *before (optional) receives the previous live settings.
    bool applyPending(Settings* before = nullptr);
    // True when something that only applies after a reboot differs (driver, pins, TSL, hostname)
    static bool rebootRequired(const Settings& before, const Settings& after);

    // ---- JSON (field level parse: type + range-of-C-type errors go to vr) ----
    static void readHardwareJson(JsonObjectConst o, HardwareConfig& hw, SecretInput* sec,
                                 settingscore::ValidationResult& vr);
    static void readSafetyJson(JsonObjectConst o, SafetyConfig& sf, settingscore::ValidationResult& vr);
    static void readMqttJson(JsonObjectConst o, MqttConfig& mq, settingscore::ValidationResult& vr);
    static void readDomeJson(JsonObjectConst o, DomeConfig& dm, settingscore::ValidationResult& vr);
    static void writeHardwareJson(JsonObject o, const HardwareConfig& hw);   // no secrets
    static void writeSafetyJson(JsonObject o, const SafetyConfig& sf);
    static void writeMqttJson(JsonObject o, const MqttConfig& mq);           // no password
    static void writeDomeJson(JsonObject o, const DomeConfig& dm);           // no identity

    // ---- Backup / restore (no secrets in the export; import never touches unique ids) ----
    String exportAllAsJson();
    bool parseImport(JsonObjectConst root, ImportPlan& plan, settingscore::ValidationResult& vr);
    void applyImport(const ImportPlan& plan);   // validated plan; WiFi list written to NVS

    // ---- API key (only a SHA-256 digest is kept) ----
    bool apiKeySet() const { return _apiKeySet; }
    void setApiKey(const char* key);            // "" clears (any task, lock protected)
    bool verifyApiKey(const char* candidate, size_t len) const;   // constant-time digest compare

    bool configRecovered() const { return _configRecovered; }
    // Stored values that were invalid at boot and replaced ("section.field"); empty = none
    const std::vector<std::string>& configSanitized() const { return _sanitized; }

    // ---- Accessors ----
    HardwareConfig& hardware() { return _s.hardware; }
    const HardwareConfig& hardware() const { return _s.hardware; }
    DomeConfig& dome() { return _s.dome; }
    const DomeConfig& dome() const { return _s.dome; }
    SafetyConfig& safety() { return _s.safety; }
    const SafetyConfig& safety() const { return _s.safety; }
    MqttConfig& mqtt() { return _s.mqtt; }
    const MqttConfig& mqtt() const { return _s.mqtt; }

    void applyDefaults();

private:
    Preferences _nvs;
    Settings    _s;

    // Candidate hand-over from handlers to loop() (see commit()/applyPending())
    mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;   // guards _s writes, _pend*, api key hash
    Settings    _pend;
    SecretInput _pendSec;
    volatile bool _hasPending = false;

    volatile bool _savePending = false;
    volatile bool _secretsDirty = false;
    unsigned long _saveRetryAt = 0;
    bool          _configRecovered = false;
    std::vector<std::string> _sanitized;

    uint8_t _apiKeyHash[32] = {0};
    bool    _apiKeySet = false;

    static constexpr const char* NVS_NAMESPACE = "wifi";
    static constexpr const char* NVS_NAMESPACE_DOME = "dome";
    static constexpr const char* NVS_NAMESPACE_SEC = "sec";
    static constexpr const char* SETTINGS_FILE = "/config.json";
    static constexpr const char* SETTINGS_TMP  = "/config.tmp";
    static constexpr const char* SETTINGS_BAD  = "/config.bad.json";

    struct LoadInfo;
    bool _loadConfigFile(LoadInfo& info);
    void _sanitizeLoaded(LoadInfo& info);
    bool _parseConfigFile(const char* path, DynamicJsonDocument& doc);
    bool _legacyDomeFromNvs(DomeConfig& dm);
    void _eraseLegacyDomeNvs();
    void _loadSecrets(const LoadInfo& info, bool existingDevice);
    bool _saveSecrets();
    void _loadDomeIdentity();
    void _generateDomeUUID(char* out, size_t out_size);
    bool _nvsHasKey(const char* ns, const char* key);
};
