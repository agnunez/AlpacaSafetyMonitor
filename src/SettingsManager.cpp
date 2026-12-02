#include "SettingsManager.h"
#include "SettingsMigration.h"
#include "SettingsSanitizer.h"
#include <mbedtls/sha256.h>
#include <limits>
#include <math.h>
#include <type_traits>

using settingscore::ValidationResult;

// ---------------------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------------------
namespace {

std::string fieldName(const char* prefix, const char* key)
{
    std::string f = prefix;
    f += key;
    return f;
}

// Numeric field: absent -> untouched; wrong type / fractional integer / out of range of the
// C type -> error (the value is NOT narrowed silently).
template <typename T>
void rdNum(JsonObjectConst o, const char* key, T& dst, const char* prefix, ValidationResult& vr)
{
    if (!o.containsKey(key)) return;
    JsonVariantConst v = o[key];
    if (!v.is<double>()) { vr.add(fieldName(prefix, key), "must be a number"); return; }
    double d = v.as<double>();
    if (std::is_floating_point<T>::value) {
        if (!std::isfinite(d)) { vr.add(fieldName(prefix, key), "must be a finite number"); return; }
        dst = (T)d;
        return;
    }
    if (d != floor(d)) { vr.add(fieldName(prefix, key), "must be an integer"); return; }
    if (d < (double)std::numeric_limits<T>::lowest() || d > (double)std::numeric_limits<T>::max()) {
        char msg[64];
        snprintf(msg, sizeof(msg), "out of range (%.0f..%.0f)",
                 (double)std::numeric_limits<T>::lowest(), (double)std::numeric_limits<T>::max());
        vr.add(fieldName(prefix, key), msg);
        return;
    }
    dst = (T)d;
}

void rdBool(JsonObjectConst o, const char* key, bool& dst, const char* prefix, ValidationResult& vr)
{
    if (!o.containsKey(key)) return;
    JsonVariantConst v = o[key];
    if (!v.is<bool>()) { vr.add(fieldName(prefix, key), "must be true or false"); return; }
    dst = v.as<bool>();
}

// String into a fixed buffer; too long -> error (never truncated silently)
bool rdStr(JsonObjectConst o, const char* key, char* dst, size_t cap, const char* prefix, ValidationResult& vr)
{
    if (!o.containsKey(key)) return false;
    JsonVariantConst v = o[key];
    if (!v.is<const char*>()) { vr.add(fieldName(prefix, key), "must be a string"); return false; }
    const char* s = v.as<const char*>();
    if (strlen(s) >= cap) {
        char msg[48];
        snprintf(msg, sizeof(msg), "too long (max %u)", (unsigned)(cap - 1));
        vr.add(fieldName(prefix, key), msg);
        return false;
    }
    strlcpy(dst, s, cap);
    return true;
}

void readThreshold(JsonObjectConst parent, const char* name, SafetyThreshold& t, ValidationResult& vr)
{
    if (!parent.containsKey(name)) return;
    if (!parent[name].is<JsonObjectConst>()) { vr.add(fieldName("safety.", name), "must be an object"); return; }
    JsonObjectConst th = parent[name];
    std::string prefix = std::string("safety.") + name + ".";
    rdNum(th, "arm", t.arm_value, prefix.c_str(), vr);
    rdNum(th, "disarm", t.disarm_value, prefix.c_str(), vr);
    rdNum(th, "weight", t.weight, prefix.c_str(), vr);
    rdBool(th, "enabled", t.enabled, prefix.c_str(), vr);
    rdBool(th, "veto", t.veto, prefix.c_str(), vr);
}

void writeThreshold(JsonObject parent, const char* name, const SafetyThreshold& t)
{
    JsonObject th = parent.createNestedObject(name);
    th["arm"] = t.arm_value;
    th["disarm"] = t.disarm_value;
    th["weight"] = t.weight;
    th["enabled"] = t.enabled;
    th["veto"] = t.veto;
}

void sha256Of(const char* s, uint8_t out[32])
{
    mbedtls_sha256_ret((const unsigned char*)s, strlen(s), out, 0);
}

} // namespace

struct SettingsManager::LoadInfo {
    bool needSave = false;           // config.json must be (re)written
    bool migrated = false;           // v1 -> v2
    bool domeFromNvs = false;
    bool moveMqttPassword = false;
    bool moveApiKey = false;
    char apiKey[33] = {0};
};

// ---------------------------------------------------------------------------------------
// begin / defaults
// ---------------------------------------------------------------------------------------
bool SettingsManager::_nvsHasKey(const char* ns, const char* key)
{
    if (!_nvs.begin(ns, true)) return false;      // read-only: fails if the namespace does not exist
    bool has = _nvs.isKey(key);
    _nvs.end();
    return has;
}

bool SettingsManager::begin()
{
    applyDefaults();

    // Ensure NVS namespace exists (open read-write creates it if missing)
    if (_nvs.begin(NVS_NAMESPACE, false)) {
        _nvs.end();
    } else {
        Serial.println(F("# SettingsManager: WARNING - NVS namespace creation failed"));
    }

    if (!SPIFFS.begin(true)) {
        Serial.println(F("# SettingsManager: SPIFFS mount failed"));
        LoadInfo none;
        _loadSecrets(none, true);
        _loadDomeIdentity();
        return false;
    }

    // An "existing" device (first v2 boot after a v1 firmware) has config / wifi / dome identity
    // stored already. Decided BEFORE anything below creates data.
    bool existingDevice = SPIFFS.exists(SETTINGS_FILE) || SPIFFS.exists(SETTINGS_TMP) ||
                          _nvsHasKey(NVS_NAMESPACE, "count") || _nvsHasKey(NVS_NAMESPACE_DOME, "uid");

    LoadInfo info;
    _loadConfigFile(info);
    _loadSecrets(info, existingDevice);          // secrets reach NVS BEFORE config.json loses them
    if (_secretsDirty) {
        _secretsDirty = false;
        if (!_saveSecrets()) _secretsDirty = true;
    }
    if (info.needSave) {
        if (saveNow()) {
            if (info.migrated) {
                Serial.println(F("# SettingsManager: config.json migrated to schema v2"));
                if (info.domeFromNvs) _eraseLegacyDomeNvs();
            }
        } else {
            _savePending = true;                 // retry from loop()
        }
    }
    _loadDomeIdentity();

    settingscore::ValidationResult vr;
    settingscore::validateSettings(_s, vr);
    if (!vr.ok()) Serial.printf("# SettingsManager: WARNING loaded config has invalid values: %s\n", vr.summary().c_str());
    return true;
}

void SettingsManager::applyDefaults()
{
    settingsApplyDefaults(_s);
    memset(_apiKeyHash, 0, sizeof(_apiKeyHash));
    _apiKeySet = false;
}

// ---------------------------------------------------------------------------------------
// WiFi credentials in NVS
// ---------------------------------------------------------------------------------------
bool SettingsManager::loadWiFiCredentials(WiFiCredential* creds, uint8_t& count)
{
    if (!_nvs.begin(NVS_NAMESPACE, true)) { // read-only; fails if namespace doesn't exist yet
        count = 0;
        return false;
    }
    count = _nvs.getUChar("count", 0);
    if (count > MAX_WIFI_NETWORKS) count = MAX_WIFI_NETWORKS;

    for (uint8_t i = 0; i < count; i++) {
        char key_ssid[12], key_pass[12], key_prio[12];
        snprintf(key_ssid, sizeof(key_ssid), "ssid%d", i);
        snprintf(key_pass, sizeof(key_pass), "pass%d", i);
        snprintf(key_prio, sizeof(key_prio), "prio%d", i);

        String ssid = _nvs.getString(key_ssid, "");
        String pass = _nvs.getString(key_pass, "");
        strlcpy(creds[i].ssid, ssid.c_str(), sizeof(creds[i].ssid));
        strlcpy(creds[i].password, pass.c_str(), sizeof(creds[i].password));
        creds[i].priority = _nvs.getChar(key_prio, i);
    }
    _nvs.end();
    return count > 0;
}

bool SettingsManager::saveWiFiCredentials(const WiFiCredential* creds, uint8_t count)
{
    if (count > MAX_WIFI_NETWORKS) count = MAX_WIFI_NETWORKS;

    _nvs.begin(NVS_NAMESPACE, false); // read-write
    uint8_t storedCount = _nvs.getUChar("count", 0);
    _nvs.putUChar("count", count);

    for (uint8_t i = 0; i < count; i++) {
        char key_ssid[12], key_pass[12], key_prio[12];
        snprintf(key_ssid, sizeof(key_ssid), "ssid%d", i);
        snprintf(key_pass, sizeof(key_pass), "pass%d", i);
        snprintf(key_prio, sizeof(key_prio), "prio%d", i);

        _nvs.putString(key_ssid, creds[i].ssid);
        _nvs.putString(key_pass, creds[i].password);
        _nvs.putChar(key_prio, creds[i].priority);
    }

    // Clear leftover entries of the previous (longer) list
    for (uint8_t i = count; i < storedCount && i < MAX_WIFI_NETWORKS; i++) {
        char key_ssid[12], key_pass[12], key_prio[12];
        snprintf(key_ssid, sizeof(key_ssid), "ssid%d", i);
        snprintf(key_pass, sizeof(key_pass), "pass%d", i);
        snprintf(key_prio, sizeof(key_prio), "prio%d", i);
        _nvs.remove(key_ssid);
        _nvs.remove(key_pass);
        _nvs.remove(key_prio);
    }

    _nvs.end();
    return true;
}

// ---------------------------------------------------------------------------------------
// Section JSON: write (no secrets, no identity)
// ---------------------------------------------------------------------------------------
void SettingsManager::writeHardwareJson(JsonObject o, const HardwareConfig& hw)
{
    o["i2c_sda"] = hw.i2c_sda;
    o["i2c_scl"] = hw.i2c_scl;
    o["bme280_addr"] = hw.bme280_addr;
    o["mlx90614_addr"] = hw.mlx90614_addr;
    o["tsl2591_enabled"] = hw.tsl2591_enabled;
    o["wifi_led_pin"] = hw.wifi_led_pin;
    o["measure_interval_ms"] = hw.measure_interval_ms;
    o["hostname"] = hw.hostname;
    o["ntp_server"] = hw.ntp_server;
    o["sqm_offset"] = hw.sqm_offset;
}

void SettingsManager::writeDomeJson(JsonObject o, const DomeConfig& dm)
{
    o["driver_type"] = dm.driver_type;
    o["endstop_open_pin"] = dm.endstop_open_pin;
    o["endstop_close_pin"] = dm.endstop_close_pin;
    o["endstop_active_low"] = dm.endstop_active_low;
    o["hb_rpwm_pin"] = dm.hb_rpwm_pin;
    o["hb_lpwm_pin"] = dm.hb_lpwm_pin;
    o["hb_en_pin"] = dm.hb_en_pin;
    o["hb_is_r_pin"] = dm.hb_is_r_pin;
    o["hb_is_l_pin"] = dm.hb_is_l_pin;
    o["hb_pwm_freq"] = dm.hb_pwm_freq;
    o["hb_ramp_ms"] = dm.hb_ramp_ms;
    o["hb_max_duty_pct"] = dm.hb_max_duty_pct;
    o["hb_overcurrent_raw"] = dm.hb_overcurrent_raw;
    o["hb_blanking_ms"] = dm.hb_blanking_ms;
    o["gate_pin"] = dm.gate_pin;
    o["gate_active_low"] = dm.gate_active_low;
    o["button_open_pin"] = dm.button_open_pin;
    o["button_close_pin"] = dm.button_close_pin;
    o["button_stop_pin"] = dm.button_stop_pin;
    o["beacon_pin"] = dm.beacon_pin;
    o["beacon_active_high"] = dm.beacon_active_high;
    o["move_timeout_ms"] = dm.move_timeout_ms;
    o["reversal_ms"] = dm.reversal_ms;
    o["debounce_ms"] = dm.debounce_ms;
    o["retry_pause_ms"] = dm.retry_pause_ms;
    o["prewarn_ms"] = dm.prewarn_ms;
    o["min_travel_ms"] = dm.min_travel_ms;
    o["endstop_release_ms"] = dm.endstop_release_ms;
    o["override_expiry_s"] = dm.override_expiry_s;
    o["stale_safety_ms"] = dm.stale_safety_ms;
    o["boot_grace_ms"] = dm.boot_grace_ms;
    o["supervisor_backoff_ms"] = dm.supervisor_backoff_ms;
    o["supervisor_max_attempts"] = dm.supervisor_max_attempts;
}

void SettingsManager::writeSafetyJson(JsonObject o, const SafetyConfig& sf)
{
    writeThreshold(o, "temperature", sf.temperature);
    writeThreshold(o, "sky_temp", sf.sky_temp);
    writeThreshold(o, "humidity", sf.humidity);
    writeThreshold(o, "dew_margin", sf.dew_margin);
    o["delay_to_open_s"] = sf.delay_to_open_s;
    o["delay_to_close_s"] = sf.delay_to_close_s;
    o["trend_window_s"] = sf.trend_window_s;
    o["trend_threshold"] = sf.trend_threshold;
    o["sky_trend_threshold"] = sf.sky_trend_threshold;
    o["stale_min_ms"] = sf.stale_min_ms;
    o["stale_interval_factor"] = sf.stale_interval_factor;
}

void SettingsManager::writeMqttJson(JsonObject o, const MqttConfig& mq)
{
    o["enabled"] = mq.enabled;
    o["broker"] = mq.broker;
    o["port"] = mq.port;
    o["username"] = mq.username;
    o["topic_prefix"] = mq.topic_prefix;
    o["publish_interval_ms"] = mq.publish_interval_ms;
}

// ---------------------------------------------------------------------------------------
// Section JSON: read (absent key = unchanged; wrong type / out of C-type range = error)
// ---------------------------------------------------------------------------------------
void SettingsManager::readHardwareJson(JsonObjectConst o, HardwareConfig& hw, SecretInput* sec, ValidationResult& vr)
{
    const char* P = "hardware.";
    rdNum(o, "i2c_sda", hw.i2c_sda, P, vr);
    rdNum(o, "i2c_scl", hw.i2c_scl, P, vr);
    rdNum(o, "bme280_addr", hw.bme280_addr, P, vr);
    rdNum(o, "mlx90614_addr", hw.mlx90614_addr, P, vr);
    rdBool(o, "tsl2591_enabled", hw.tsl2591_enabled, P, vr);
    rdNum(o, "wifi_led_pin", hw.wifi_led_pin, P, vr);
    rdNum(o, "measure_interval_ms", hw.measure_interval_ms, P, vr);
    rdStr(o, "hostname", hw.hostname, sizeof(hw.hostname), P, vr);
    rdStr(o, "ntp_server", hw.ntp_server, sizeof(hw.ntp_server), P, vr);
    rdNum(o, "sqm_offset", hw.sqm_offset, P, vr);
    rdStr(o, "ap_password", hw.ap_password, sizeof(hw.ap_password), P, vr);   // secret: only if present
    if (sec && rdStr(o, "api_key", sec->apiKey, sizeof(sec->apiKey), P, vr)) sec->apiKeyPresent = true;
}

void SettingsManager::readSafetyJson(JsonObjectConst o, SafetyConfig& sf, ValidationResult& vr)
{
    const char* P = "safety.";
    readThreshold(o, "temperature", sf.temperature, vr);
    readThreshold(o, "sky_temp", sf.sky_temp, vr);
    readThreshold(o, "humidity", sf.humidity, vr);
    readThreshold(o, "dew_margin", sf.dew_margin, vr);
    rdNum(o, "delay_to_open_s", sf.delay_to_open_s, P, vr);
    rdNum(o, "delay_to_close_s", sf.delay_to_close_s, P, vr);
    rdNum(o, "trend_window_s", sf.trend_window_s, P, vr);
    rdNum(o, "trend_threshold", sf.trend_threshold, P, vr);
    rdNum(o, "sky_trend_threshold", sf.sky_trend_threshold, P, vr);
    rdNum(o, "stale_min_ms", sf.stale_min_ms, P, vr);
    rdNum(o, "stale_interval_factor", sf.stale_interval_factor, P, vr);
}

void SettingsManager::readMqttJson(JsonObjectConst o, MqttConfig& mq, ValidationResult& vr)
{
    const char* P = "mqtt.";
    rdBool(o, "enabled", mq.enabled, P, vr);
    rdStr(o, "broker", mq.broker, sizeof(mq.broker), P, vr);
    rdNum(o, "port", mq.port, P, vr);
    rdStr(o, "username", mq.username, sizeof(mq.username), P, vr);
    rdStr(o, "password", mq.password, sizeof(mq.password), P, vr);      // secret: only if present
    rdStr(o, "topic_prefix", mq.topic_prefix, sizeof(mq.topic_prefix), P, vr);
    rdNum(o, "publish_interval_ms", mq.publish_interval_ms, P, vr);
}

void SettingsManager::readDomeJson(JsonObjectConst o, DomeConfig& d, ValidationResult& vr)
{
    // NOTE: unique_id / last_state are deliberately NOT read (identity is never imported)
    const char* P = "dome.";
    rdNum(o, "driver_type", d.driver_type, P, vr);
    rdNum(o, "endstop_open_pin", d.endstop_open_pin, P, vr);
    rdNum(o, "endstop_close_pin", d.endstop_close_pin, P, vr);
    rdBool(o, "endstop_active_low", d.endstop_active_low, P, vr);
    rdNum(o, "hb_rpwm_pin", d.hb_rpwm_pin, P, vr);
    rdNum(o, "hb_lpwm_pin", d.hb_lpwm_pin, P, vr);
    rdNum(o, "hb_en_pin", d.hb_en_pin, P, vr);
    rdNum(o, "hb_is_r_pin", d.hb_is_r_pin, P, vr);
    rdNum(o, "hb_is_l_pin", d.hb_is_l_pin, P, vr);
    rdNum(o, "hb_pwm_freq", d.hb_pwm_freq, P, vr);
    rdNum(o, "hb_ramp_ms", d.hb_ramp_ms, P, vr);
    rdNum(o, "hb_max_duty_pct", d.hb_max_duty_pct, P, vr);
    rdNum(o, "hb_overcurrent_raw", d.hb_overcurrent_raw, P, vr);
    rdNum(o, "hb_blanking_ms", d.hb_blanking_ms, P, vr);
    rdNum(o, "gate_pin", d.gate_pin, P, vr);
    rdBool(o, "gate_active_low", d.gate_active_low, P, vr);
    rdNum(o, "button_open_pin", d.button_open_pin, P, vr);
    rdNum(o, "button_close_pin", d.button_close_pin, P, vr);
    rdNum(o, "button_stop_pin", d.button_stop_pin, P, vr);
    rdNum(o, "beacon_pin", d.beacon_pin, P, vr);
    rdBool(o, "beacon_active_high", d.beacon_active_high, P, vr);
    rdNum(o, "move_timeout_ms", d.move_timeout_ms, P, vr);
    rdNum(o, "reversal_ms", d.reversal_ms, P, vr);
    rdNum(o, "debounce_ms", d.debounce_ms, P, vr);
    rdNum(o, "retry_pause_ms", d.retry_pause_ms, P, vr);
    rdNum(o, "prewarn_ms", d.prewarn_ms, P, vr);
    rdNum(o, "min_travel_ms", d.min_travel_ms, P, vr);
    rdNum(o, "endstop_release_ms", d.endstop_release_ms, P, vr);
    rdNum(o, "override_expiry_s", d.override_expiry_s, P, vr);
    rdNum(o, "stale_safety_ms", d.stale_safety_ms, P, vr);
    rdNum(o, "boot_grace_ms", d.boot_grace_ms, P, vr);
    rdNum(o, "supervisor_backoff_ms", d.supervisor_backoff_ms, P, vr);
    rdNum(o, "supervisor_max_attempts", d.supervisor_max_attempts, P, vr);
}

// ---------------------------------------------------------------------------------------
// Candidate validation / commit
// ---------------------------------------------------------------------------------------
void SettingsManager::validateCandidate(const Settings& cand, const SecretInput* sec, ValidationResult& vr)
{
    settingscore::validateSettings(cand, vr);
    if (sec && sec->apiKeyPresent) settingscore::validateApiKey(sec->apiKey, vr);
}

Settings SettingsManager::snapshot() const
{
    Settings out;
    portENTER_CRITICAL(&_mux);
    out = _hasPending ? _pend : _s;
    portEXIT_CRITICAL(&_mux);
    return out;
}

void SettingsManager::commit(const Settings& cand, const SecretInput* sec)
{
    portENTER_CRITICAL(&_mux);
    _pend = cand;
    if (sec && sec->apiKeyPresent) {          // keep an earlier, not yet applied key change
        _pendSec.apiKeyPresent = true;
        memcpy(_pendSec.apiKey, sec->apiKey, sizeof(_pendSec.apiKey));
    }
    _hasPending = true;
    portEXIT_CRITICAL(&_mux);
}

bool SettingsManager::applyPending(Settings* before)
{
    if (!_hasPending) return false;
    SecretInput sec;
    portENTER_CRITICAL(&_mux);
    if (before) *before = _s;
    // Identity never comes from a candidate
    char    uid[sizeof(_s.dome.unique_id)];
    uint8_t lastState = _s.dome.last_state;
    memcpy(uid, _s.dome.unique_id, sizeof(uid));

    _s.hardware = _pend.hardware;
    _s.safety   = _pend.safety;
    _s.mqtt     = _pend.mqtt;
    _s.dome     = _pend.dome;

    memcpy(_s.dome.unique_id, uid, sizeof(uid));
    _s.dome.last_state = lastState;
    sec = _pendSec;
    _pendSec = SecretInput();
    _hasPending = false;
    portEXIT_CRITICAL(&_mux);

    if (sec.apiKeyPresent) setApiKey(sec.apiKey);
    memset(&sec, 0, sizeof(sec));
    _secretsDirty = true;       // mqtt password / AP password may have changed
    _savePending = true;
    return true;
}

bool SettingsManager::rebootRequired(const Settings& a, const Settings& b)
{
    const DomeConfig& x = a.dome;
    const DomeConfig& y = b.dome;
    return x.driver_type != y.driver_type ||
        x.endstop_open_pin != y.endstop_open_pin || x.endstop_close_pin != y.endstop_close_pin ||
        x.endstop_active_low != y.endstop_active_low ||
        x.hb_rpwm_pin != y.hb_rpwm_pin || x.hb_lpwm_pin != y.hb_lpwm_pin ||
        x.hb_en_pin != y.hb_en_pin || x.hb_is_r_pin != y.hb_is_r_pin ||
        x.hb_is_l_pin != y.hb_is_l_pin || x.hb_pwm_freq != y.hb_pwm_freq ||
        x.hb_ramp_ms != y.hb_ramp_ms || x.hb_max_duty_pct != y.hb_max_duty_pct ||
        x.hb_overcurrent_raw != y.hb_overcurrent_raw || x.hb_blanking_ms != y.hb_blanking_ms ||
        x.gate_pin != y.gate_pin || x.gate_active_low != y.gate_active_low ||
        x.button_open_pin != y.button_open_pin || x.button_close_pin != y.button_close_pin ||
        x.button_stop_pin != y.button_stop_pin || x.beacon_pin != y.beacon_pin ||
        x.beacon_active_high != y.beacon_active_high ||
        a.hardware.tsl2591_enabled != b.hardware.tsl2591_enabled ||
        strcmp(a.hardware.hostname, b.hardware.hostname) != 0;
}

// ---------------------------------------------------------------------------------------
// API key (SHA-256 digest only)
// ---------------------------------------------------------------------------------------
void SettingsManager::setApiKey(const char* key)
{
    uint8_t h[32] = {0};
    bool set = key && key[0] != '\0';
    if (set) sha256Of(key, h);
    portENTER_CRITICAL(&_mux);
    memcpy(_apiKeyHash, h, sizeof(h));
    _apiKeySet = set;
    portEXIT_CRITICAL(&_mux);
    _secretsDirty = true;
}

bool SettingsManager::verifyApiKey(const char* candidate, size_t len) const
{
    uint8_t stored[32];
    bool set;
    portENTER_CRITICAL(&_mux);
    set = _apiKeySet;
    memcpy(stored, _apiKeyHash, sizeof(stored));
    portEXIT_CRITICAL(&_mux);
    if (!set) return false;
    uint8_t h[32];
    // hash exactly `len` bytes (the candidate may not be NUL terminated at len)
    mbedtls_sha256_ret((const unsigned char*)candidate, len, h, 0);
    return settingscore::constTimeEqual(h, stored, sizeof(h));
}

// ---------------------------------------------------------------------------------------
// Secrets + identity in NVS
// ---------------------------------------------------------------------------------------
void SettingsManager::_loadSecrets(const LoadInfo& info, bool existingDevice)
{
    // 1) moved from a v1 config.json -> becomes dirty (written to NVS by begin())
    if (info.moveApiKey) {
        setApiKey(info.apiKey);
    }
    if (info.moveMqttPassword) {
        _secretsDirty = true;                       // value already in _s.mqtt.password
    }

    if (!_nvs.begin(NVS_NAMESPACE_SEC, false)) {    // read-write creates the namespace
        Serial.println(F("# SettingsManager: WARNING - cannot open NVS 'sec'"));
        return;
    }
    if (!info.moveApiKey) {
        uint8_t h[32];
        if (_nvs.getBytes("apihash", h, sizeof(h)) == sizeof(h)) {
            memcpy(_apiKeyHash, h, sizeof(h));
            _apiKeySet = true;
        }
    }
    if (!info.moveMqttPassword) {
        String pw = _nvs.getString("mqttpw", "");
        strlcpy(_s.mqtt.password, pw.c_str(), sizeof(_s.mqtt.password));
    }
    if (_nvs.isKey("appw")) {
        String pw = _nvs.getString("appw", "");
        strlcpy(_s.hardware.ap_password, pw.c_str(), sizeof(_s.hardware.ap_password));
    } else {
        settingscore::initialApPassword(existingDevice, _s.hardware.ap_password, sizeof(_s.hardware.ap_password));
        _secretsDirty = true;
        Serial.printf("# SettingsManager: setup AP is %s\n",
                      _s.hardware.ap_password[0] ? "password protected (default)" : "OPEN (existing device)");
    }
    _nvs.end();
}

bool SettingsManager::_saveSecrets()
{
    if (!_nvs.begin(NVS_NAMESPACE_SEC, false)) return false;
    if (_apiKeySet) _nvs.putBytes("apihash", _apiKeyHash, sizeof(_apiKeyHash));
    else            _nvs.remove("apihash");
    _nvs.putString("mqttpw", _s.mqtt.password);
    _nvs.putString("appw", _s.hardware.ap_password);
    _nvs.end();
    return true;
}

void SettingsManager::_generateDomeUUID(char* out, size_t out_size)
{
    // Generate 32-hex char UUID using esp_random()
    if (out_size < 33) return;
    for (int i = 0; i < 4; i++) {
        uint32_t r = esp_random();
        snprintf(out + i * 8, out_size - i * 8, "%08X", r);
    }
    out[32] = '\0';
}

void SettingsManager::_loadDomeIdentity()
{
    if (!_nvs.begin(NVS_NAMESPACE_DOME, false)) {
        Serial.println(F("# SettingsManager: WARNING - cannot open NVS 'dome'"));
        return;
    }
    _s.dome.last_state = _nvs.getUChar("state", 4);
    String uid = _nvs.getString("uid", "");
    if (uid.length() == 32) {
        strlcpy(_s.dome.unique_id, uid.c_str(), sizeof(_s.dome.unique_id));
    } else {
        _generateDomeUUID(_s.dome.unique_id, sizeof(_s.dome.unique_id));
        _nvs.putString("uid", _s.dome.unique_id);
        Serial.printf("# SettingsManager: Generated new dome UID = %s\n", _s.dome.unique_id);
    }
    _nvs.end();
}

bool SettingsManager::saveDomeStateToNVS(uint8_t state)
{
    _s.dome.last_state = state;
    if (!_nvs.begin(NVS_NAMESPACE_DOME, false)) return false;
    _nvs.putUChar("state", state);
    _nvs.end();
    return true;
}

// Legacy (v1) dome settings: all keys of NVS namespace "dome" except uid/state.
bool SettingsManager::_legacyDomeFromNvs(DomeConfig& dm)
{
    if (!_nvs.begin(NVS_NAMESPACE_DOME, true)) return false;
    if (!_nvs.isKey("drv_type")) { _nvs.end(); return false; }

    uint8_t dt = _nvs.getUChar("drv_type", dm.driver_type);
    dm.driver_type = (dt <= 2) ? dt : 0;   // unknown value -> None
    dm.endstop_open_pin = _nvs.getChar("eo_pin", dm.endstop_open_pin);
    dm.endstop_close_pin = _nvs.getChar("ec_pin", dm.endstop_close_pin);
    dm.endstop_active_low = _nvs.getBool("e_actlow", dm.endstop_active_low);
    dm.hb_rpwm_pin = _nvs.getChar("hb_rpwm", dm.hb_rpwm_pin);
    dm.hb_lpwm_pin = _nvs.getChar("hb_lpwm", dm.hb_lpwm_pin);
    dm.hb_en_pin = _nvs.getChar("hb_en", dm.hb_en_pin);
    dm.hb_is_r_pin = _nvs.getChar("hb_isr", dm.hb_is_r_pin);
    dm.hb_is_l_pin = _nvs.getChar("hb_isl", dm.hb_is_l_pin);
    dm.hb_pwm_freq = _nvs.getULong("hb_freq", dm.hb_pwm_freq);
    dm.hb_ramp_ms = _nvs.getULong("hb_ramp", dm.hb_ramp_ms);
    dm.hb_max_duty_pct = _nvs.getUChar("hb_duty", dm.hb_max_duty_pct);
    dm.hb_overcurrent_raw = _nvs.getUShort("hb_ocraw", dm.hb_overcurrent_raw);
    dm.hb_blanking_ms = _nvs.getULong("hb_blank", dm.hb_blanking_ms);
    dm.gate_pin = _nvs.getChar("gate_pin", dm.gate_pin);
    dm.gate_active_low = _nvs.getBool("gate_alow", dm.gate_active_low);
    dm.button_open_pin = _nvs.getChar("btn_open", dm.button_open_pin);
    dm.button_close_pin = _nvs.getChar("btn_close", dm.button_close_pin);
    dm.button_stop_pin = _nvs.getChar("btn_stop", dm.button_stop_pin);
    dm.beacon_pin = _nvs.getChar("bcn_pin", dm.beacon_pin);
    dm.beacon_active_high = _nvs.getBool("bcn_ahigh", dm.beacon_active_high);
    dm.move_timeout_ms = _nvs.getULong("t_move", dm.move_timeout_ms);
    dm.reversal_ms = _nvs.getULong("t_rev", dm.reversal_ms);
    dm.debounce_ms = _nvs.getULong("t_deb", dm.debounce_ms);
    dm.retry_pause_ms = _nvs.getULong("t_retry", dm.retry_pause_ms);
    dm.prewarn_ms = _nvs.getULong("t_prewarn", dm.prewarn_ms);
    dm.min_travel_ms = _nvs.getULong("t_mintrv", dm.min_travel_ms);
    dm.endstop_release_ms = _nvs.getULong("t_estrel", dm.endstop_release_ms);
    dm.override_expiry_s = _nvs.getULong("ovr_exp_s", dm.override_expiry_s);
    dm.stale_safety_ms = _nvs.getULong("t_stale", dm.stale_safety_ms);
    dm.boot_grace_ms = _nvs.getULong("t_grace", dm.boot_grace_ms);
    dm.supervisor_backoff_ms = _nvs.getULong("t_supbo", dm.supervisor_backoff_ms);
    dm.supervisor_max_attempts = _nvs.getULong("sup_maxatt", dm.supervisor_max_attempts);
    _nvs.end();
    return true;
}

void SettingsManager::_eraseLegacyDomeNvs()
{
    static const char* const keys[] = {
        "drv_type", "eo_pin", "ec_pin", "e_actlow", "hb_rpwm", "hb_lpwm", "hb_en", "hb_isr", "hb_isl",
        "hb_freq", "hb_ramp", "hb_duty", "hb_ocraw", "hb_blank", "gate_pin", "gate_alow", "btn_open",
        "btn_close", "btn_stop", "bcn_pin", "bcn_ahigh", "t_move", "t_rev", "t_deb", "t_retry",
        "t_prewarn", "t_mintrv", "t_estrel", "ovr_exp_s", "t_stale", "t_grace", "t_supbo", "sup_maxatt"};
    if (!_nvs.begin(NVS_NAMESPACE_DOME, false)) return;
    for (const char* k : keys) _nvs.remove(k);
    _nvs.end();
    Serial.println(F("# SettingsManager: legacy NVS dome keys removed (config.json is the single source)"));
}

// ---------------------------------------------------------------------------------------
// /config.json load (+ recovery + v1 migration) and atomic save
// ---------------------------------------------------------------------------------------
bool SettingsManager::_parseConfigFile(const char* path, DynamicJsonDocument& doc)
{
    File file = SPIFFS.open(path, FILE_READ);
    if (!file) return false;
    DeserializationError error = deserializeJson(doc, file);
    file.close();
    if (error) {
        Serial.printf("# SettingsManager: %s parse error: %s\n", path, error.c_str());
        return false;
    }
    return doc.is<JsonObject>();
}

static void copyFile(const char* from, const char* to)
{
    File in = SPIFFS.open(from, FILE_READ);
    if (!in) return;
    File out = SPIFFS.open(to, FILE_WRITE);
    if (!out) { in.close(); return; }
    uint8_t buf[256];
    size_t n;
    while ((n = in.read(buf, sizeof(buf))) > 0) out.write(buf, n);
    out.close();
    in.close();
}

// Replaces invalid stored values by defaults so they cannot block later POSTs; written back once.
void SettingsManager::_sanitizeLoaded(LoadInfo& info)
{
    _sanitized.clear();
    if (settingscore::sanitizeSettings(_s, _sanitized) == 0) return;
    for (const std::string& f : _sanitized)
        Serial.printf("# SettingsManager: invalid stored value replaced: %s\n", f.c_str());
    info.needSave = true;
}

bool SettingsManager::_loadConfigFile(LoadInfo& info)
{
    // Interrupted save: config.json removed but a complete, valid config.tmp exists
    if (!SPIFFS.exists(SETTINGS_FILE) && SPIFFS.exists(SETTINGS_TMP)) {
        DynamicJsonDocument tmp(8192);
        if (_parseConfigFile(SETTINGS_TMP, tmp) && (tmp["schema_version"] | 0) >= 2) {
            SPIFFS.rename(SETTINGS_TMP, SETTINGS_FILE);
            Serial.println(F("# SettingsManager: recovered config.json from config.tmp"));
        } else {
            SPIFFS.remove(SETTINGS_TMP);
        }
    }

    settingscore::V1Inputs in;
    memset(&in, 0, sizeof(in));

    if (!SPIFFS.exists(SETTINGS_FILE)) {
        // Fresh device, or a v1 device that never saved config.json: dome may still be in NVS
        Serial.println(F("# SettingsManager: No config file, using defaults"));
        in.fromJson = _s;
        in.nvsDome = _s.dome;
        in.nvsDomeValid = _legacyDomeFromNvs(in.nvsDome);
        if (in.nvsDomeValid) {
            settingscore::V1Result res;
            settingscore::migrateV1ToV2(in, res);
            _s = res.settings;
            info.migrated = true;
            info.domeFromNvs = res.domeFromNvs;
            info.needSave = true;
            _sanitizeLoaded(info);
        }
        return true;
    }

    DynamicJsonDocument doc(8192);
    if (!_parseConfigFile(SETTINGS_FILE, doc)) {
        // Unparsable: keep the broken file for inspection, run on defaults, say so in the UI
        Serial.println(F("# SettingsManager: config.json unreadable -> kept as config.bad.json, using defaults"));
        copyFile(SETTINGS_FILE, SETTINGS_BAD);
        _configRecovered = true;
        info.needSave = true;            // writes a clean v2 file with the defaults
        return false;
    }

    JsonObjectConst root = doc.as<JsonObjectConst>();
    int version = root["schema_version"] | 0;
    ValidationResult parseErr;           // type/range problems of single fields: field keeps its default

    if (version >= 2) {
        if (root["hardware"].is<JsonObjectConst>()) readHardwareJson(root["hardware"], _s.hardware, nullptr, parseErr);
        if (root["safety"].is<JsonObjectConst>())   readSafetyJson(root["safety"], _s.safety, parseErr);
        if (root["mqtt"].is<JsonObjectConst>())     readMqttJson(root["mqtt"], _s.mqtt, parseErr);
        if (root["dome"].is<JsonObjectConst>())     readDomeJson(root["dome"], _s.dome, parseErr);
        if (!parseErr.ok()) Serial.printf("# SettingsManager: config.json field problems: %s\n", parseErr.summary().c_str());
        Serial.println(F("# SettingsManager: Config loaded (schema v2)"));
        _sanitizeLoaded(info);
        return true;
    }

    // ---- v1: read what is there, then let the pure mapping decide ----
    Serial.println(F("# SettingsManager: config.json is schema v1 -> migrating"));
    in.fromJson = _s;
    SecretInput sec;
    if (root["hardware"].is<JsonObjectConst>()) readHardwareJson(root["hardware"], in.fromJson.hardware, &sec, parseErr);
    if (root["safety"].is<JsonObjectConst>())   readSafetyJson(root["safety"], in.fromJson.safety, parseErr);
    if (root["mqtt"].is<JsonObjectConst>())     readMqttJson(root["mqtt"], in.fromJson.mqtt, parseErr);
    in.jsonHadDome = root["dome"].is<JsonObjectConst>();
    if (in.jsonHadDome) readDomeJson(root["dome"], in.fromJson.dome, parseErr);
    strlcpy(in.jsonMqttPassword, in.fromJson.mqtt.password, sizeof(in.jsonMqttPassword));
    if (sec.apiKeyPresent) strlcpy(in.jsonApiKey, sec.apiKey, sizeof(in.jsonApiKey));
    in.nvsDome = _s.dome;
    if (!in.jsonHadDome) in.nvsDomeValid = _legacyDomeFromNvs(in.nvsDome);
    if (!parseErr.ok()) Serial.printf("# SettingsManager: v1 config field problems: %s\n", parseErr.summary().c_str());

    settingscore::V1Result res;
    settingscore::migrateV1ToV2(in, res);
    _s = res.settings;
    info.migrated = true;
    info.needSave = true;
    info.domeFromNvs = res.domeFromNvs;
    info.moveMqttPassword = res.moveMqttPassword;
    info.moveApiKey = res.moveApiKey;
    strlcpy(info.apiKey, res.apiKey, sizeof(info.apiKey));
    _sanitizeLoaded(info);
    return true;
}

bool SettingsManager::saveNow()
{
    {
        DynamicJsonDocument doc(8192);
        JsonObject root = doc.to<JsonObject>();
        root["schema_version"] = kSettingsSchemaVersion;
        writeHardwareJson(root.createNestedObject("hardware"), _s.hardware);
        writeSafetyJson(root.createNestedObject("safety"), _s.safety);
        writeMqttJson(root.createNestedObject("mqtt"), _s.mqtt);
        writeDomeJson(root.createNestedObject("dome"), _s.dome);
        if (doc.overflowed()) {
            Serial.println(F("# SettingsManager: config document overflowed, not saving"));
            return false;
        }

        File file = SPIFFS.open(SETTINGS_TMP, FILE_WRITE);
        if (!file) {
            Serial.println(F("# SettingsManager: Cannot create config.tmp"));
            return false;
        }
        size_t expected = measureJson(doc);
        size_t written = serializeJson(doc, file);
        file.close();
        if (written == 0 || written != expected) {
            Serial.println(F("# SettingsManager: config.tmp write failed"));
            SPIFFS.remove(SETTINGS_TMP);
            return false;
        }
    }

    // Verify by reading the temp file back before the old one is touched
    {
        DynamicJsonDocument chk(8192);
        if (!_parseConfigFile(SETTINGS_TMP, chk) || (chk["schema_version"] | 0) != kSettingsSchemaVersion ||
            !chk["hardware"].is<JsonObject>() || !chk["dome"].is<JsonObject>()) {
            Serial.println(F("# SettingsManager: config.tmp verification failed"));
            SPIFFS.remove(SETTINGS_TMP);
            return false;
        }
    }

    SPIFFS.remove(SETTINGS_FILE);
    if (!SPIFFS.rename(SETTINGS_TMP, SETTINGS_FILE)) {
        Serial.println(F("# SettingsManager: rename config.tmp failed (recovered on next boot)"));
        return false;
    }
    Serial.println(F("# SettingsManager: Config saved"));
    return true;
}

void SettingsManager::service()
{
    if (_secretsDirty) {
        _secretsDirty = false;
        if (!_saveSecrets()) _secretsDirty = true;
    }
    if (_savePending && (long)(millis() - _saveRetryAt) >= 0) {
        _savePending = false;
        if (!saveNow()) {
            _savePending = true;
            _saveRetryAt = millis() + 5000;
        }
    }
}

// ---------------------------------------------------------------------------------------
// Export / import
// ---------------------------------------------------------------------------------------
String SettingsManager::exportAllAsJson()
{
    DynamicJsonDocument doc(8192);
    JsonObject root = doc.to<JsonObject>();
    root["schema_version"] = kSettingsSchemaVersion;
    root["secrets_included"] = false;       // WiFi passwords, MQTT password, API key, AP password
    const Settings cur = snapshot();        // consistent copy (called from the async task)
    writeHardwareJson(root.createNestedObject("hardware"), cur.hardware);
    JsonObject dm = root.createNestedObject("dome");
    writeDomeJson(dm, cur.dome);
    dm["unique_id"] = cur.dome.unique_id;   // informational only: never imported
    writeSafetyJson(root.createNestedObject("safety"), cur.safety);
    writeMqttJson(root.createNestedObject("mqtt"), cur.mqtt);

    WiFiCredential creds[MAX_WIFI_NETWORKS];
    uint8_t count = 0;
    loadWiFiCredentials(creds, count);
    JsonArray wifiArr = root.createNestedArray("wifi_networks");
    for (uint8_t i = 0; i < count; i++) {
        JsonObject net = wifiArr.createNestedObject();
        net["ssid"] = creds[i].ssid;
        net["priority"] = creds[i].priority;
    }

    String output;
    serializeJsonPretty(doc, output);
    return output;
}

bool SettingsManager::parseImport(JsonObjectConst root, ImportPlan& plan, ValidationResult& vr)
{
    plan.cand = snapshot();
    plan.secrets = SecretInput();
    plan.wifiCount = 0;
    plan.wifiPresent = false;

    bool any = false;
    auto section = [&](const char* name) -> bool {
        if (!root.containsKey(name)) return false;
        if (!root[name].is<JsonObjectConst>()) { vr.add(name, "must be an object"); return false; }
        any = true;
        return true;
    };
    if (section("hardware")) readHardwareJson(root["hardware"], plan.cand.hardware, &plan.secrets, vr);
    if (section("dome"))     readDomeJson(root["dome"], plan.cand.dome, vr);        // unique_id ignored
    if (section("safety"))   readSafetyJson(root["safety"], plan.cand.safety, vr);
    if (section("mqtt"))     readMqttJson(root["mqtt"], plan.cand.mqtt, vr);

    if (root.containsKey("wifi_networks")) {
        if (!root["wifi_networks"].is<JsonArrayConst>()) {
            vr.add("wifi_networks", "must be an array");
        } else {
            any = true;
            plan.wifiPresent = true;
            WiFiCredential cur[MAX_WIFI_NETWORKS];
            uint8_t curCount = 0;
            loadWiFiCredentials(cur, curCount);
            uint8_t idx = 0;
            for (JsonObjectConst net : root["wifi_networks"].as<JsonArrayConst>()) {
                if (plan.wifiCount >= MAX_WIFI_NETWORKS) { vr.add("wifi_networks", "at most 3 networks"); break; }
                WiFiCredential& c = plan.wifi[plan.wifiCount];
                memset(&c, 0, sizeof(c));
                std::string pfx = "wifi_networks[" + std::to_string(idx) + "].";
                const char* ssid = net["ssid"] | "";
                if (!net["ssid"].is<const char*>() || ssid[0] == '\0' || strlen(ssid) > 32) {
                    vr.add(pfx + "ssid", "required, 1..32 characters");
                } else {
                    strlcpy(c.ssid, ssid, sizeof(c.ssid));
                }
                if (net.containsKey("password")) {
                    // explicit (e.g. file from an older firmware): applied
                    rdStr(net, "password", c.password, sizeof(c.password), pfx.c_str(), vr);
                } else {
                    // secrets are not exported: keep the stored password of the same SSID
                    for (uint8_t k = 0; k < curCount; k++)
                        if (strcmp(cur[k].ssid, c.ssid) == 0) { strlcpy(c.password, cur[k].password, sizeof(c.password)); break; }
                }
                c.priority = (int8_t)plan.wifiCount;
                rdNum(net, "priority", c.priority, pfx.c_str(), vr);
                plan.wifiCount++;
                idx++;
            }
        }
    }

    if (!any && vr.ok()) vr.add("(root)", "no known settings section (hardware, dome, safety, mqtt, wifi_networks)");
    validateCandidate(plan.cand, &plan.secrets, vr);
    return vr.ok();
}

void SettingsManager::applyImport(const ImportPlan& plan)
{
    commit(plan.cand, &plan.secrets);
    if (plan.wifiPresent) saveWiFiCredentials(plan.wifi, plan.wifiCount);
    Serial.println(F("# SettingsManager: Import applied"));
}
