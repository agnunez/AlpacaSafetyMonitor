#include "SettingsManager.h"
#include "PinValidation.h"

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
        return false;
    }

    loadSettings();
    return true;
}

void SettingsManager::applyDefaults()
{
    // Hardware
    _hw.i2c_sda = DEFAULT_I2C_SDA;
    _hw.i2c_scl = DEFAULT_I2C_SCL;
    _hw.bme280_addr = DEFAULT_BME280_ADDR;
    _hw.mlx90614_addr = DEFAULT_MLX90614_ADDR;
    _hw.tsl2591_enabled = DEFAULT_TSL2591_ENABLED;
    _hw.wifi_led_pin = DEFAULT_WIFI_LED_PIN;
    _hw.measure_interval_ms = DEFAULT_MEASURE_INTERVAL_MS;
    strlcpy(_hw.hostname, DEFAULT_HOSTNAME, sizeof(_hw.hostname));
    memset(_hw.api_key, 0, sizeof(_hw.api_key));

    // Dome
    _dome.driver_type        = DEFAULT_DOME_DRIVER_TYPE;
    _dome.endstop_open_pin   = DEFAULT_DOME_ENDSTOP_OPEN_PIN;
    _dome.endstop_close_pin  = DEFAULT_DOME_ENDSTOP_CLOSE_PIN;
    _dome.endstop_active_low = DEFAULT_DOME_ENDSTOP_ACTIVE_LOW;
    _dome.hb_rpwm_pin        = DEFAULT_HB_RPWM_PIN;
    _dome.hb_lpwm_pin        = DEFAULT_HB_LPWM_PIN;
    _dome.hb_en_pin          = DEFAULT_HB_EN_PIN;
    _dome.hb_is_r_pin        = DEFAULT_HB_IS_R_PIN;
    _dome.hb_is_l_pin        = DEFAULT_HB_IS_L_PIN;
    _dome.hb_pwm_freq        = DEFAULT_HB_PWM_FREQ;
    _dome.hb_ramp_ms         = DEFAULT_HB_RAMP_MS;
    _dome.hb_max_duty_pct    = DEFAULT_HB_MAX_DUTY_PCT;
    _dome.hb_overcurrent_raw = DEFAULT_HB_OVERCURRENT_RAW;
    _dome.hb_blanking_ms     = DEFAULT_HB_BLANKING_MS;
    _dome.gate_pin           = DEFAULT_GATE_PIN;
    _dome.gate_active_low    = DEFAULT_GATE_ACTIVE_LOW;
    _dome.button_open_pin    = DEFAULT_BUTTON_OPEN_PIN;
    _dome.button_close_pin   = DEFAULT_BUTTON_CLOSE_PIN;
    _dome.button_stop_pin    = DEFAULT_BUTTON_STOP_PIN;
    _dome.beacon_pin         = DEFAULT_BEACON_PIN;
    _dome.beacon_active_high = DEFAULT_BEACON_ACTIVE_HIGH;
    _dome.move_timeout_ms    = DEFAULT_DOME_MOVE_TIMEOUT_MS;
    _dome.reversal_ms        = DEFAULT_DOME_REVERSAL_MS;
    _dome.debounce_ms        = DEFAULT_DOME_DEBOUNCE_MS;
    _dome.retry_pause_ms     = DEFAULT_DOME_RETRY_PAUSE_MS;
    _dome.prewarn_ms         = DEFAULT_DOME_PREWARN_MS;
    _dome.min_travel_ms      = DEFAULT_DOME_MIN_TRAVEL_MS;
    _dome.endstop_release_ms = DEFAULT_DOME_ENDSTOP_RELEASE_MS;
    _dome.override_expiry_s  = DEFAULT_DOME_OVERRIDE_EXPIRY_S;
    _dome.stale_safety_ms    = DEFAULT_DOME_STALE_SAFETY_MS;
    _dome.boot_grace_ms      = DEFAULT_DOME_BOOT_GRACE_MS;
    _dome.supervisor_backoff_ms = DEFAULT_DOME_SUP_BACKOFF_MS;
    _dome.supervisor_max_attempts = DEFAULT_DOME_SUP_MAX_ATTEMPTS;
    _dome.last_state         = 4;  // Error
    memset(_dome.unique_id, 0, sizeof(_dome.unique_id));

    // Safety thresholds with hysteresis
    _safety.temperature = { DEFAULT_TEMP_ARM, DEFAULT_TEMP_DISARM, DEFAULT_TEMP_WEIGHT, true, DEFAULT_TEMP_VETO };
    _safety.sky_temp    = { DEFAULT_SKY_ARM, DEFAULT_SKY_DISARM, DEFAULT_SKY_WEIGHT, true, DEFAULT_SKY_VETO };
    _safety.humidity    = { DEFAULT_HUMID_ARM, DEFAULT_HUMID_DISARM, DEFAULT_HUMID_WEIGHT, true, DEFAULT_HUMID_VETO };
    _safety.dew_margin  = { DEFAULT_DEW_ARM, DEFAULT_DEW_DISARM, DEFAULT_DEW_WEIGHT, true, DEFAULT_DEW_VETO };
    _safety.delay_to_open_s = DEFAULT_DELAY_TO_OPEN;
    _safety.delay_to_close_s = DEFAULT_DELAY_TO_CLOSE;
    _safety.trend_window_s = DEFAULT_TREND_WINDOW_S;
    _safety.trend_threshold = DEFAULT_TREND_THRESHOLD;

    // MQTT
    _mqtt.enabled = false;
    memset(_mqtt.broker, 0, sizeof(_mqtt.broker));
    _mqtt.port = DEFAULT_MQTT_PORT;
    memset(_mqtt.username, 0, sizeof(_mqtt.username));
    memset(_mqtt.password, 0, sizeof(_mqtt.password));
    strlcpy(_mqtt.topic_prefix, DEFAULT_MQTT_TOPIC, sizeof(_mqtt.topic_prefix));
    _mqtt.publish_interval_ms = DEFAULT_MQTT_INTERVAL;
}

// --- WiFi credentials in NVS ---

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

    // Clear any leftover entries (only if they exist)
    uint8_t storedCount = _nvs.getUChar("count", 0);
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

// --- App settings in SPIFFS JSON ---

void SettingsManager::_writeHardwareJson(JsonObject& obj)
{
    obj["i2c_sda"] = _hw.i2c_sda;
    obj["i2c_scl"] = _hw.i2c_scl;
    obj["bme280_addr"] = _hw.bme280_addr;
    obj["mlx90614_addr"] = _hw.mlx90614_addr;
    obj["tsl2591_enabled"] = _hw.tsl2591_enabled;
    obj["wifi_led_pin"] = _hw.wifi_led_pin;
    obj["measure_interval_ms"] = _hw.measure_interval_ms;
    obj["hostname"] = _hw.hostname;
    obj["api_key"] = _hw.api_key;
}

void SettingsManager::_readHardwareJson(JsonObject& obj)
{
    _hw.i2c_sda = obj["i2c_sda"] | _hw.i2c_sda;
    _hw.i2c_scl = obj["i2c_scl"] | _hw.i2c_scl;
    _hw.bme280_addr = obj["bme280_addr"] | _hw.bme280_addr;
    _hw.mlx90614_addr = obj["mlx90614_addr"] | _hw.mlx90614_addr;
    _hw.tsl2591_enabled = obj["tsl2591_enabled"] | _hw.tsl2591_enabled;
    _hw.wifi_led_pin = obj["wifi_led_pin"] | _hw.wifi_led_pin;
    _hw.measure_interval_ms = obj["measure_interval_ms"] | _hw.measure_interval_ms;
    const char* hostname = obj["hostname"];
    if (hostname) strlcpy(_hw.hostname, hostname, sizeof(_hw.hostname));
    const char* apikey = obj["api_key"];
    if (apikey) strlcpy(_hw.api_key, apikey, sizeof(_hw.api_key));
}

void SettingsManager::_writeDomeJson(JsonObject& obj)
{
    obj["driver_type"] = _dome.driver_type;
    obj["endstop_open_pin"] = _dome.endstop_open_pin;
    obj["endstop_close_pin"] = _dome.endstop_close_pin;
    obj["endstop_active_low"] = _dome.endstop_active_low;
    obj["hb_rpwm_pin"] = _dome.hb_rpwm_pin;
    obj["hb_lpwm_pin"] = _dome.hb_lpwm_pin;
    obj["hb_en_pin"] = _dome.hb_en_pin;
    obj["hb_is_r_pin"] = _dome.hb_is_r_pin;
    obj["hb_is_l_pin"] = _dome.hb_is_l_pin;
    obj["hb_pwm_freq"] = _dome.hb_pwm_freq;
    obj["hb_ramp_ms"] = _dome.hb_ramp_ms;
    obj["hb_max_duty_pct"] = _dome.hb_max_duty_pct;
    obj["hb_overcurrent_raw"] = _dome.hb_overcurrent_raw;
    obj["hb_blanking_ms"] = _dome.hb_blanking_ms;
    obj["gate_pin"] = _dome.gate_pin;
    obj["gate_active_low"] = _dome.gate_active_low;
    obj["button_open_pin"] = _dome.button_open_pin;
    obj["button_close_pin"] = _dome.button_close_pin;
    obj["button_stop_pin"] = _dome.button_stop_pin;
    obj["beacon_pin"] = _dome.beacon_pin;
    obj["beacon_active_high"] = _dome.beacon_active_high;
    obj["move_timeout_ms"] = _dome.move_timeout_ms;
    obj["reversal_ms"] = _dome.reversal_ms;
    obj["debounce_ms"] = _dome.debounce_ms;
    obj["retry_pause_ms"] = _dome.retry_pause_ms;
    obj["prewarn_ms"] = _dome.prewarn_ms;
    obj["min_travel_ms"] = _dome.min_travel_ms;
    obj["endstop_release_ms"] = _dome.endstop_release_ms;
    obj["override_expiry_s"] = _dome.override_expiry_s;
    obj["stale_safety_ms"] = _dome.stale_safety_ms;
    obj["boot_grace_ms"] = _dome.boot_grace_ms;
    obj["supervisor_backoff_ms"] = _dome.supervisor_backoff_ms;
    obj["supervisor_max_attempts"] = _dome.supervisor_max_attempts;
    obj["unique_id"] = _dome.unique_id;   // informational; never imported
}

void SettingsManager::_readDomeJson(JsonObject& obj)
{
    // NOTE: unique_id is deliberately NOT read (import must not overwrite device identity)
    int dt = obj["driver_type"] | (int)_dome.driver_type;
    _dome.driver_type = (dt >= 0 && dt <= 2) ? (uint8_t)dt : 0;
    _dome.endstop_open_pin = obj["endstop_open_pin"] | _dome.endstop_open_pin;
    _dome.endstop_close_pin = obj["endstop_close_pin"] | _dome.endstop_close_pin;
    _dome.endstop_active_low = obj["endstop_active_low"] | _dome.endstop_active_low;
    _dome.hb_rpwm_pin = obj["hb_rpwm_pin"] | _dome.hb_rpwm_pin;
    _dome.hb_lpwm_pin = obj["hb_lpwm_pin"] | _dome.hb_lpwm_pin;
    _dome.hb_en_pin = obj["hb_en_pin"] | _dome.hb_en_pin;
    _dome.hb_is_r_pin = obj["hb_is_r_pin"] | _dome.hb_is_r_pin;
    _dome.hb_is_l_pin = obj["hb_is_l_pin"] | _dome.hb_is_l_pin;
    _dome.hb_pwm_freq = obj["hb_pwm_freq"] | _dome.hb_pwm_freq;
    _dome.hb_ramp_ms = obj["hb_ramp_ms"] | _dome.hb_ramp_ms;
    _dome.hb_max_duty_pct = obj["hb_max_duty_pct"] | _dome.hb_max_duty_pct;
    _dome.hb_overcurrent_raw = obj["hb_overcurrent_raw"] | _dome.hb_overcurrent_raw;
    _dome.hb_blanking_ms = obj["hb_blanking_ms"] | _dome.hb_blanking_ms;
    _dome.gate_pin = obj["gate_pin"] | _dome.gate_pin;
    _dome.gate_active_low = obj["gate_active_low"] | _dome.gate_active_low;
    _dome.button_open_pin = obj["button_open_pin"] | _dome.button_open_pin;
    _dome.button_close_pin = obj["button_close_pin"] | _dome.button_close_pin;
    _dome.button_stop_pin = obj["button_stop_pin"] | _dome.button_stop_pin;
    _dome.beacon_pin = obj["beacon_pin"] | _dome.beacon_pin;
    _dome.beacon_active_high = obj["beacon_active_high"] | _dome.beacon_active_high;
    _dome.move_timeout_ms = obj["move_timeout_ms"] | _dome.move_timeout_ms;
    _dome.reversal_ms = obj["reversal_ms"] | _dome.reversal_ms;
    _dome.debounce_ms = obj["debounce_ms"] | _dome.debounce_ms;
    _dome.retry_pause_ms = obj["retry_pause_ms"] | _dome.retry_pause_ms;
    _dome.prewarn_ms = obj["prewarn_ms"] | _dome.prewarn_ms;
    _dome.min_travel_ms = obj["min_travel_ms"] | _dome.min_travel_ms;
    _dome.endstop_release_ms = obj["endstop_release_ms"] | _dome.endstop_release_ms;
    _dome.override_expiry_s = obj["override_expiry_s"] | _dome.override_expiry_s;
    _dome.stale_safety_ms = obj["stale_safety_ms"] | _dome.stale_safety_ms;
    _dome.boot_grace_ms = obj["boot_grace_ms"] | _dome.boot_grace_ms;
    _dome.supervisor_backoff_ms = obj["supervisor_backoff_ms"] | _dome.supervisor_backoff_ms;
    _dome.supervisor_max_attempts = obj["supervisor_max_attempts"] | _dome.supervisor_max_attempts;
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

bool SettingsManager::loadDomeFromNVS()
{
    if (!_nvs.begin(NVS_NAMESPACE_DOME, true)) {
        // namespace doesn't exist yet -- create defaults and persist
        _nvs.end();
        if (_nvs.begin(NVS_NAMESPACE_DOME, false)) {
            _generateDomeUUID(_dome.unique_id, sizeof(_dome.unique_id));
            _nvs.end();
            saveDomeToNVS();
            Serial.printf("# SettingsManager: Generated new dome UID = %s\n", _dome.unique_id);
        }
        return false;
    }

    uint8_t dt = _nvs.getUChar("drv_type", _dome.driver_type);
    _dome.driver_type = (dt <= 2) ? dt : 0;   // unknown value -> None
    _dome.endstop_open_pin = _nvs.getChar("eo_pin", _dome.endstop_open_pin);
    _dome.endstop_close_pin = _nvs.getChar("ec_pin", _dome.endstop_close_pin);
    _dome.endstop_active_low = _nvs.getBool("e_actlow", _dome.endstop_active_low);
    _dome.hb_rpwm_pin = _nvs.getChar("hb_rpwm", _dome.hb_rpwm_pin);
    _dome.hb_lpwm_pin = _nvs.getChar("hb_lpwm", _dome.hb_lpwm_pin);
    _dome.hb_en_pin = _nvs.getChar("hb_en", _dome.hb_en_pin);
    _dome.hb_is_r_pin = _nvs.getChar("hb_isr", _dome.hb_is_r_pin);
    _dome.hb_is_l_pin = _nvs.getChar("hb_isl", _dome.hb_is_l_pin);
    _dome.hb_pwm_freq = _nvs.getULong("hb_freq", _dome.hb_pwm_freq);
    _dome.hb_ramp_ms = _nvs.getULong("hb_ramp", _dome.hb_ramp_ms);
    _dome.hb_max_duty_pct = _nvs.getUChar("hb_duty", _dome.hb_max_duty_pct);
    _dome.hb_overcurrent_raw = _nvs.getUShort("hb_ocraw", _dome.hb_overcurrent_raw);
    _dome.hb_blanking_ms = _nvs.getULong("hb_blank", _dome.hb_blanking_ms);
    _dome.gate_pin = _nvs.getChar("gate_pin", _dome.gate_pin);
    _dome.gate_active_low = _nvs.getBool("gate_alow", _dome.gate_active_low);
    _dome.button_open_pin = _nvs.getChar("btn_open", _dome.button_open_pin);
    _dome.button_close_pin = _nvs.getChar("btn_close", _dome.button_close_pin);
    _dome.button_stop_pin = _nvs.getChar("btn_stop", _dome.button_stop_pin);
    _dome.beacon_pin = _nvs.getChar("bcn_pin", _dome.beacon_pin);
    _dome.beacon_active_high = _nvs.getBool("bcn_ahigh", _dome.beacon_active_high);
    _dome.move_timeout_ms = _nvs.getULong("t_move", _dome.move_timeout_ms);
    _dome.reversal_ms = _nvs.getULong("t_rev", _dome.reversal_ms);
    _dome.debounce_ms = _nvs.getULong("t_deb", _dome.debounce_ms);
    _dome.retry_pause_ms = _nvs.getULong("t_retry", _dome.retry_pause_ms);
    _dome.prewarn_ms = _nvs.getULong("t_prewarn", _dome.prewarn_ms);
    _dome.min_travel_ms = _nvs.getULong("t_mintrv", _dome.min_travel_ms);
    _dome.endstop_release_ms = _nvs.getULong("t_estrel", _dome.endstop_release_ms);
    _dome.override_expiry_s = _nvs.getULong("ovr_exp_s", _dome.override_expiry_s);
    _dome.stale_safety_ms = _nvs.getULong("t_stale", _dome.stale_safety_ms);
    _dome.boot_grace_ms = _nvs.getULong("t_grace", _dome.boot_grace_ms);
    _dome.supervisor_backoff_ms = _nvs.getULong("t_supbo", _dome.supervisor_backoff_ms);
    _dome.supervisor_max_attempts = _nvs.getULong("sup_maxatt", _dome.supervisor_max_attempts);
    _dome.last_state = _nvs.getUChar("state", _dome.last_state);

    String uid = _nvs.getString("uid", "");
    if (uid.length() == 32) {
        strlcpy(_dome.unique_id, uid.c_str(), sizeof(_dome.unique_id));
    } else {
        _nvs.end();
        // generate and persist
        _generateDomeUUID(_dome.unique_id, sizeof(_dome.unique_id));
        if (_nvs.begin(NVS_NAMESPACE_DOME, false)) {
            _nvs.putString("uid", _dome.unique_id);
            _nvs.end();
        }
        Serial.printf("# SettingsManager: Generated new dome UID = %s\n", _dome.unique_id);
        return true;
    }

    _nvs.end();
    return true;
}

bool SettingsManager::saveDomeToNVS()
{
    if (!_nvs.begin(NVS_NAMESPACE_DOME, false)) {
        return false;
    }
    _nvs.putUChar("drv_type", _dome.driver_type);
    _nvs.putChar("eo_pin", _dome.endstop_open_pin);
    _nvs.putChar("ec_pin", _dome.endstop_close_pin);
    _nvs.putBool("e_actlow", _dome.endstop_active_low);
    _nvs.putChar("hb_rpwm", _dome.hb_rpwm_pin);
    _nvs.putChar("hb_lpwm", _dome.hb_lpwm_pin);
    _nvs.putChar("hb_en", _dome.hb_en_pin);
    _nvs.putChar("hb_isr", _dome.hb_is_r_pin);
    _nvs.putChar("hb_isl", _dome.hb_is_l_pin);
    _nvs.putULong("hb_freq", _dome.hb_pwm_freq);
    _nvs.putULong("hb_ramp", _dome.hb_ramp_ms);
    _nvs.putUChar("hb_duty", _dome.hb_max_duty_pct);
    _nvs.putUShort("hb_ocraw", _dome.hb_overcurrent_raw);
    _nvs.putULong("hb_blank", _dome.hb_blanking_ms);
    _nvs.putChar("gate_pin", _dome.gate_pin);
    _nvs.putBool("gate_alow", _dome.gate_active_low);
    _nvs.putChar("btn_open", _dome.button_open_pin);
    _nvs.putChar("btn_close", _dome.button_close_pin);
    _nvs.putChar("btn_stop", _dome.button_stop_pin);
    _nvs.putChar("bcn_pin", _dome.beacon_pin);
    _nvs.putBool("bcn_ahigh", _dome.beacon_active_high);
    _nvs.putULong("t_move", _dome.move_timeout_ms);
    _nvs.putULong("t_rev", _dome.reversal_ms);
    _nvs.putULong("t_deb", _dome.debounce_ms);
    _nvs.putULong("t_retry", _dome.retry_pause_ms);
    _nvs.putULong("t_prewarn", _dome.prewarn_ms);
    _nvs.putULong("t_mintrv", _dome.min_travel_ms);
    _nvs.putULong("t_estrel", _dome.endstop_release_ms);
    _nvs.putULong("ovr_exp_s", _dome.override_expiry_s);
    _nvs.putULong("t_stale", _dome.stale_safety_ms);
    _nvs.putULong("t_grace", _dome.boot_grace_ms);
    _nvs.putULong("t_supbo", _dome.supervisor_backoff_ms);
    _nvs.putULong("sup_maxatt", _dome.supervisor_max_attempts);
    _nvs.putUChar("state", _dome.last_state);
    if (strlen(_dome.unique_id) == 32) {
        _nvs.putString("uid", _dome.unique_id);
    }
    _nvs.end();
    return true;
}

bool SettingsManager::saveDomeStateToNVS(uint8_t state)
{
    _dome.last_state = state;
    if (!_nvs.begin(NVS_NAMESPACE_DOME, false)) return false;
    _nvs.putUChar("state", state);
    _nvs.end();
    return true;
}

static void writeThresholdJson(JsonObject& obj, const char* name, const SafetyThreshold& t)
{
    JsonObject th = obj.createNestedObject(name);
    th["arm"] = t.arm_value;
    th["disarm"] = t.disarm_value;
    th["weight"] = t.weight;
    th["enabled"] = t.enabled;
    th["veto"] = t.veto;
}

static void readThresholdJson(JsonObject& obj, const char* name, SafetyThreshold& t)
{
    if (JsonObject th = obj[name]) {
        t.arm_value = th["arm"] | t.arm_value;
        t.disarm_value = th["disarm"] | t.disarm_value;
        t.weight = th["weight"] | t.weight;
        t.enabled = th["enabled"] | t.enabled;
        t.veto = th["veto"] | t.veto;
    }
}

void SettingsManager::_writeSafetyJson(JsonObject& obj)
{
    writeThresholdJson(obj, "temperature", _safety.temperature);
    writeThresholdJson(obj, "sky_temp", _safety.sky_temp);
    writeThresholdJson(obj, "humidity", _safety.humidity);
    writeThresholdJson(obj, "dew_margin", _safety.dew_margin);
    obj["delay_to_open_s"] = _safety.delay_to_open_s;
    obj["delay_to_close_s"] = _safety.delay_to_close_s;
    obj["trend_window_s"] = _safety.trend_window_s;
    obj["trend_threshold"] = _safety.trend_threshold;
}

void SettingsManager::_readSafetyJson(JsonObject& obj)
{
    readThresholdJson(obj, "temperature", _safety.temperature);
    readThresholdJson(obj, "sky_temp", _safety.sky_temp);
    readThresholdJson(obj, "humidity", _safety.humidity);
    readThresholdJson(obj, "dew_margin", _safety.dew_margin);
    _safety.delay_to_open_s = obj["delay_to_open_s"] | _safety.delay_to_open_s;
    _safety.delay_to_close_s = obj["delay_to_close_s"] | _safety.delay_to_close_s;
    _safety.trend_window_s = obj["trend_window_s"] | _safety.trend_window_s;
    _safety.trend_threshold = obj["trend_threshold"] | _safety.trend_threshold;
}

void SettingsManager::_writeMqttJson(JsonObject& obj)
{
    obj["enabled"] = _mqtt.enabled;
    obj["broker"] = _mqtt.broker;
    obj["port"] = _mqtt.port;
    obj["username"] = _mqtt.username;
    obj["password"] = _mqtt.password;
    obj["topic_prefix"] = _mqtt.topic_prefix;
    obj["publish_interval_ms"] = _mqtt.publish_interval_ms;
}

void SettingsManager::_readMqttJson(JsonObject& obj)
{
    _mqtt.enabled = obj["enabled"] | _mqtt.enabled;
    const char* broker = obj["broker"];
    if (broker) strlcpy(_mqtt.broker, broker, sizeof(_mqtt.broker));
    _mqtt.port = obj["port"] | _mqtt.port;
    const char* user = obj["username"];
    if (user) strlcpy(_mqtt.username, user, sizeof(_mqtt.username));
    const char* pass = obj["password"];
    if (pass) strlcpy(_mqtt.password, pass, sizeof(_mqtt.password));
    const char* topic = obj["topic_prefix"];
    if (topic) strlcpy(_mqtt.topic_prefix, topic, sizeof(_mqtt.topic_prefix));
    _mqtt.publish_interval_ms = obj["publish_interval_ms"] | _mqtt.publish_interval_ms;
}

bool SettingsManager::loadSettings()
{
    File file = SPIFFS.open(SETTINGS_FILE, FILE_READ);
    if (!file) {
        Serial.println(F("# SettingsManager: No config file, using defaults"));
        return false;
    }

    DynamicJsonDocument doc(6144);
    DeserializationError error = deserializeJson(doc, file);
    file.close();

    if (error) {
        Serial.print(F("# SettingsManager: JSON parse error: "));
        Serial.println(error.c_str());
        return false;
    }

    JsonObject root = doc.as<JsonObject>();

    if (JsonObject hw = root["hardware"]) _readHardwareJson(hw);
    if (JsonObject sf = root["safety"])   _readSafetyJson(sf);
    if (JsonObject mq = root["mqtt"])     _readMqttJson(mq);

    Serial.println(F("# SettingsManager: Config loaded"));
    return true;
}

bool SettingsManager::saveSettings()
{
    DynamicJsonDocument doc(6144);
    JsonObject root = doc.to<JsonObject>();

    JsonObject hw = root.createNestedObject("hardware");
    _writeHardwareJson(hw);
    JsonObject sf = root.createNestedObject("safety");
    _writeSafetyJson(sf);
    JsonObject mq = root.createNestedObject("mqtt");
    _writeMqttJson(mq);

    SPIFFS.remove(SETTINGS_FILE);
    File file = SPIFFS.open(SETTINGS_FILE, FILE_WRITE);
    if (!file) {
        Serial.println(F("# SettingsManager: Cannot create config file"));
        return false;
    }

    if (serializeJson(doc, file) == 0) {
        Serial.println(F("# SettingsManager: JSON write failed"));
        file.close();
        return false;
    }

    file.close();
    Serial.println(F("# SettingsManager: Config saved"));
    return true;
}

String SettingsManager::exportAllAsJson()
{
    DynamicJsonDocument doc(8192);
    JsonObject root = doc.to<JsonObject>();

    // App settings
    JsonObject hw = root.createNestedObject("hardware");
    _writeHardwareJson(hw);
    JsonObject dm = root.createNestedObject("dome");
    _writeDomeJson(dm);
    JsonObject sf = root.createNestedObject("safety");
    _writeSafetyJson(sf);
    JsonObject mq = root.createNestedObject("mqtt");
    _writeMqttJson(mq);

    // WiFi credentials
    WiFiCredential creds[MAX_WIFI_NETWORKS];
    uint8_t count = 0;
    loadWiFiCredentials(creds, count);

    JsonArray wifiArr = root.createNestedArray("wifi_networks");
    for (uint8_t i = 0; i < count; i++) {
        JsonObject net = wifiArr.createNestedObject();
        net["ssid"] = creds[i].ssid;
        net["password"] = creds[i].password;
        net["priority"] = creds[i].priority;
    }

    String output;
    serializeJsonPretty(doc, output);
    return output;
}

bool SettingsManager::importFromJson(const String& json)
{
    DynamicJsonDocument doc(8192);
    DeserializationError error = deserializeJson(doc, json);
    if (error) {
        Serial.print(F("# SettingsManager: Import parse error: "));
        Serial.println(error.c_str());
        return false;
    }

    JsonObject root = doc.as<JsonObject>();

    // Validate structure before applying
    if (!root.containsKey("hardware") && !root.containsKey("safety")) {
        Serial.println(F("# SettingsManager: Import missing required sections"));
        return false;
    }

    if (JsonObject hw_obj = root["hardware"]) _readHardwareJson(hw_obj);
    if (JsonObject dm_obj = root["dome"]) {
        DomeConfig backup = _dome;
        _readDomeJson(dm_obj);
        char verr[96];
        if (!validateDomeConfig(_dome, _hw, verr, sizeof(verr))) {
            Serial.printf("# SettingsManager: Import rejected, invalid dome config: %s\n", verr);
            _dome = backup;
            return false;
        }
        saveDomeToNVS();
    }
    if (JsonObject sf_obj = root["safety"])   _readSafetyJson(sf_obj);
    if (JsonObject mq_obj = root["mqtt"])     _readMqttJson(mq_obj);

    // Import WiFi credentials if present
    if (JsonArray wifiArr = root["wifi_networks"]) {
        WiFiCredential creds[MAX_WIFI_NETWORKS];
        uint8_t count = 0;
        for (JsonObject net : wifiArr) {
            if (count >= MAX_WIFI_NETWORKS) break;
            strlcpy(creds[count].ssid, net["ssid"] | "", sizeof(creds[count].ssid));
            strlcpy(creds[count].password, net["password"] | "", sizeof(creds[count].password));
            creds[count].priority = net["priority"] | (int8_t)count;
            count++;
        }
        saveWiFiCredentials(creds, count);
    }

    saveSettings();
    Serial.println(F("# SettingsManager: Import complete"));
    return true;
}
