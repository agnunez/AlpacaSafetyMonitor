#pragma once
// Pure (no Arduino, no I/O) decision logic of the settings storage migration, so it can be
// tested natively. The device code (SettingsManager) only gathers the inputs and performs the
// writes.
//
//   v1 -> v2:  /config.json had no "schema_version"; secrets (mqtt password, api key) were in
//              the file; dome configuration lived in the NVS namespace "dome".
#include "SettingsTypes.h"
#include <stddef.h>

namespace settingscore {

struct V1Inputs {
    Settings   fromJson;            // defaults overlaid with the values found in the v1 config.json
    bool       jsonHadDome;         // config.json contained a "dome" object
    bool       nvsDomeValid;        // the legacy NVS "dome" namespace held saved settings
    DomeConfig nvsDome;             // legacy NVS dome settings (only meaningful if nvsDomeValid)
    char       jsonMqttPassword[65];   // "" if absent
    char       jsonApiKey[33];         // "" if absent
};

struct V1Result {
    Settings settings;              // v2 settings; identity fields (unique_id, last_state) cleared
    bool     domeFromNvs;           // dome section came from the legacy NVS keys
    bool     moveMqttPassword;      // a plaintext MQTT password must be moved into NVS
    bool     moveApiKey;            // a plaintext API key must be hashed into NVS
    char     apiKey[33];
};

// Never loses a user setting: JSON values win, the dome section falls back to the legacy NVS
// keys when config.json had none, secrets found in the file are reported for relocation.
void migrateV1ToV2(const V1Inputs& in, V1Result& out);

// Setup-AP password for a device that has none stored yet:
//   fresh device     -> DEFAULT_AP_PASSWORD
//   existing (v1) device -> "" (open AP, as before) so nobody is locked out by the update
void initialApPassword(bool existingDevice, char* out, size_t outSize);

// Constant-time equality of two equally long byte buffers (digest comparison)
bool constTimeEqual(const uint8_t* a, const uint8_t* b, size_t n);

} // namespace settingscore
