#include "SettingsMigration.h"
#include <string.h>
#include "Config.h"

namespace settingscore {

void migrateV1ToV2(const V1Inputs& in, V1Result& out)
{
    memset(&out, 0, sizeof(out));
    out.settings = in.fromJson;

    if (!in.jsonHadDome && in.nvsDomeValid) {
        out.settings.dome = in.nvsDome;
        out.domeFromNvs = true;
    }
    // Identity is stored separately (NVS); a migration never carries it over
    out.settings.dome.unique_id[0] = '\0';
    out.settings.dome.last_state = 4;

    // Secrets leave the settings structs' persisted form: the caller stores them in NVS
    out.settings.hardware.ap_password[0] = '\0';
    if (in.jsonMqttPassword[0]) {
        strncpy(out.settings.mqtt.password, in.jsonMqttPassword, sizeof(out.settings.mqtt.password) - 1);
        out.settings.mqtt.password[sizeof(out.settings.mqtt.password) - 1] = '\0';
        out.moveMqttPassword = true;
    }
    if (in.jsonApiKey[0]) {
        strncpy(out.apiKey, in.jsonApiKey, sizeof(out.apiKey) - 1);
        out.apiKey[sizeof(out.apiKey) - 1] = '\0';
        out.moveApiKey = true;
    }
}

void initialApPassword(bool existingDevice, char* out, size_t outSize)
{
    if (outSize == 0) return;
    out[0] = '\0';
    if (existingDevice) return;
    strncpy(out, DEFAULT_AP_PASSWORD, outSize - 1);
    out[outSize - 1] = '\0';
}

bool constTimeEqual(const uint8_t* a, const uint8_t* b, size_t n)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
}

} // namespace settingscore
