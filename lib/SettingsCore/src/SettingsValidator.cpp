#include "SettingsValidator.h"
#include <math.h>
#include <string.h>
#include <stdio.h>

namespace settingscore {

namespace {

const int8_t OUT_PINS[] = {4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
const int8_t IN_ONLY_PINS[] = {34, 35, 36, 39};
const int8_t ADC1_PINS[] = {32, 33, 34, 35, 36, 39};

template <size_t N>
bool inList(const int8_t (&list)[N], int pin)
{
    for (size_t i = 0; i < N; i++) if (list[i] == pin) return true;
    return false;
}

bool inRangeU(uint32_t v, uint32_t lo, uint32_t hi) { return v >= lo && v <= hi; }

std::string fmt(const char* f, long a = 0, long b = 0)
{
    char buf[96];
    snprintf(buf, sizeof(buf), f, a, b);
    return buf;
}

void rangeU(ValidationResult& vr, const char* field, uint32_t v, uint32_t lo, uint32_t hi)
{
    if (!inRangeU(v, lo, hi)) vr.add(field, fmt("must be %ld..%ld", (long)lo, (long)hi));
}

void rangeF(ValidationResult& vr, const std::string& field, float v, float lo, float hi, const char* msg)
{
    if (!std::isfinite(v) || v < lo || v > hi) vr.add(field, msg);
}

void finiteF(ValidationResult& vr, const std::string& field, float v)
{
    if (!std::isfinite(v)) vr.add(field, "must be a finite number");
}

// Generic GPIO of the hardware section (LED, I2C): 0..39, not a flash pin; outputs not input-only
bool hwPinOk(int pin, bool needOutput)
{
    if (pin < 0 || pin > 39) return false;
    if (pin >= 6 && pin <= 11) return false;     // SPI flash
    if (needOutput && pin >= 34) return false;   // input-only
    return true;
}

bool isBadChar(char c) { return (unsigned char)c < 0x20 || c == 0x7F; }

void checkString(ValidationResult& vr, const char* field, const char* s, size_t cap)
{
    size_t n = strnlen(s, cap);
    if (n >= cap) { vr.add(field, fmt("too long (max %ld)", (long)(cap - 1))); return; }
    for (size_t i = 0; i < n; i++)
        if (isBadChar(s[i])) { vr.add(field, "contains control characters"); return; }
}

void validateThreshold(const SafetyThreshold& t, const char* name, ValidationResult& vr)
{
    std::string p = std::string("safety.") + name;
    finiteF(vr, p + ".arm", t.arm_value);
    finiteF(vr, p + ".disarm", t.disarm_value);
    rangeF(vr, p + ".weight", t.weight, 0.0f, 1.0f, "must be 0..1");
}

} // namespace

bool pinAllowedOutput(int pin)
{
    if (pin < 0) return true;
    return inList(OUT_PINS, pin);
}

bool pinAllowedInput(int pin)
{
    if (pin < 0) return true;
    return inList(OUT_PINS, pin) || inList(IN_ONLY_PINS, pin);
}

bool pinAllowedAdc1(int pin)
{
    if (pin < 0) return true;
    return inList(ADC1_PINS, pin);
}

void validateApiKey(const char* key, ValidationResult& vr)
{
    size_t n = strnlen(key, 64);
    if (n > 32) { vr.add("hardware.api_key", "too long (max 32)"); return; }
    for (size_t i = 0; i < n; i++)
        if (isBadChar(key[i])) { vr.add("hardware.api_key", "contains control characters"); return; }
}

void validateHardware(const HardwareConfig& hw, ValidationResult& vr)
{
    // hostname: 1..32 of [A-Za-z0-9_-]
    size_t hl = strnlen(hw.hostname, sizeof(hw.hostname));
    if (hl == 0 || hl >= sizeof(hw.hostname)) {
        vr.add("hardware.hostname", "must be 1..32 characters");
    } else {
        for (size_t i = 0; i < hl; i++) {
            char c = hw.hostname[i];
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
            if (!ok) { vr.add("hardware.hostname", "only letters, digits, '-' and '_' are allowed"); break; }
        }
    }

    // ntp_server: "" (disabled) or a hostname / IP of 1..63 characters [A-Za-z0-9.-]
    size_t nl = strnlen(hw.ntp_server, sizeof(hw.ntp_server));
    if (nl >= sizeof(hw.ntp_server)) {
        vr.add("hardware.ntp_server", "too long (max 63)");
    } else {
        for (size_t i = 0; i < nl; i++) {
            char c = hw.ntp_server[i];
            bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
            if (!ok) { vr.add("hardware.ntp_server", "only letters, digits, '-' and '.' are allowed (empty = NTP off)"); break; }
        }
    }

    if (!hwPinOk(hw.i2c_sda, true)) vr.add("hardware.i2c_sda", "invalid GPIO (0..33, not 6..11)");
    if (!hwPinOk(hw.i2c_scl, true)) vr.add("hardware.i2c_scl", "invalid GPIO (0..33, not 6..11)");
    if (hw.wifi_led_pin >= 0 && !hwPinOk(hw.wifi_led_pin, true))
        vr.add("hardware.wifi_led_pin", "invalid GPIO (-1 or 0..33, not 6..11)");

    if (hw.bme280_addr < 0x08 || hw.bme280_addr > 0x77) vr.add("hardware.bme280_addr", "must be a 7-bit I2C address 0x08..0x77");
    if (hw.mlx90614_addr < 0x08 || hw.mlx90614_addr > 0x77) vr.add("hardware.mlx90614_addr", "must be a 7-bit I2C address 0x08..0x77");
    if (hw.bme280_addr == hw.mlx90614_addr) vr.add("hardware.mlx90614_addr", "must differ from bme280_addr");

    rangeU(vr, "hardware.measure_interval_ms", hw.measure_interval_ms, 3000, 3600000);
    rangeF(vr, "hardware.sqm_offset", hw.sqm_offset, -20.0f, 20.0f, "must be -20..20");

    size_t pl = strnlen(hw.ap_password, sizeof(hw.ap_password));
    if (pl > 63) vr.add("hardware.ap_password", "too long (max 63)");
    else if (pl != 0 && pl < 8) vr.add("hardware.ap_password", "must be empty (open AP) or at least 8 characters");
}

void validateSafety(const SafetyConfig& sf, ValidationResult& vr)
{
    validateThreshold(sf.temperature, "temperature", vr);
    validateThreshold(sf.sky_temp, "sky_temp", vr);
    validateThreshold(sf.humidity, "humidity", vr);
    validateThreshold(sf.dew_margin, "dew_margin", vr);
    rangeF(vr, "safety.delay_to_open_s", sf.delay_to_open_s, 0.0f, 86400.0f, "must be 0..86400 s");
    rangeF(vr, "safety.delay_to_close_s", sf.delay_to_close_s, 0.0f, 86400.0f, "must be 0..86400 s");
    rangeF(vr, "safety.trend_window_s", sf.trend_window_s, 60.0f, 3600.0f, "must be 60..3600 s");
    if (!std::isfinite(sf.trend_threshold) || sf.trend_threshold <= 0.0f || sf.trend_threshold > 1000.0f)
        vr.add("safety.trend_threshold", "must be > 0 (and <= 1000)");
    if (!std::isfinite(sf.sky_trend_threshold) || sf.sky_trend_threshold <= 0.0f || sf.sky_trend_threshold > 1000.0f)
        vr.add("safety.sky_trend_threshold", "must be > 0 (and <= 1000)");
    rangeU(vr, "safety.stale_min_ms", sf.stale_min_ms, 5000, 3600000);
    rangeU(vr, "safety.stale_interval_factor", sf.stale_interval_factor, 1, 20);
}

void validateMqtt(const MqttConfig& mq, ValidationResult& vr)
{
    checkString(vr, "mqtt.broker", mq.broker, sizeof(mq.broker));
    checkString(vr, "mqtt.username", mq.username, sizeof(mq.username));
    checkString(vr, "mqtt.password", mq.password, sizeof(mq.password));
    checkString(vr, "mqtt.topic_prefix", mq.topic_prefix, sizeof(mq.topic_prefix));
    if (mq.port < 1) vr.add("mqtt.port", "must be 1..65535");     // upper bound is the uint16 type
    rangeU(vr, "mqtt.publish_interval_ms", mq.publish_interval_ms, 5000, 86400000);
    if (mq.enabled && mq.broker[0] == '\0') vr.add("mqtt.broker", "required when MQTT is enabled");
    if (strchr(mq.topic_prefix, '#') || strchr(mq.topic_prefix, '+'))
        vr.add("mqtt.topic_prefix", "must not contain wildcards (# or +)");
    if (mq.topic_prefix[0] == '\0') vr.add("mqtt.topic_prefix", "must not be empty");
}

void validateDome(const DomeConfig& dm, const HardwareConfig& hw, ValidationResult& vr)
{
    if (dm.driver_type > 2) { vr.add("dome.driver_type", "invalid driver_type"); return; }

    auto outPin = [&](int pin, const char* name) {
        if (pin >= 0 && !pinAllowedOutput(pin)) vr.add(std::string("dome.") + name, fmt("GPIO%ld cannot be used as output", pin));
    };
    auto inPin = [&](int pin, const char* name) {
        if (pin >= 0 && !pinAllowedInput(pin)) vr.add(std::string("dome.") + name, fmt("GPIO%ld cannot be used as input", pin));
    };
    auto adcPin = [&](int pin, const char* name) {
        if (pin >= 0 && !pinAllowedAdc1(pin)) vr.add(std::string("dome.") + name, fmt("GPIO%ld is not an ADC1 pin", pin));
    };

    if (dm.driver_type == 1) {
        if (dm.hb_rpwm_pin < 0 || dm.hb_lpwm_pin < 0 || dm.hb_en_pin < 0)
            vr.add("dome.hb_rpwm_pin", "H-bridge needs RPWM, LPWM and EN pins");
        outPin(dm.hb_rpwm_pin, "hb_rpwm_pin");
        outPin(dm.hb_lpwm_pin, "hb_lpwm_pin");
        outPin(dm.hb_en_pin, "hb_en_pin");
        adcPin(dm.hb_is_r_pin, "hb_is_r_pin");
        adcPin(dm.hb_is_l_pin, "hb_is_l_pin");
    } else if (dm.driver_type == 2) {
        if (dm.gate_pin < 0) vr.add("dome.gate_pin", "gate driver needs gate_pin");
        outPin(dm.gate_pin, "gate_pin");
    }
    if (dm.driver_type != 0) {
        if (dm.endstop_open_pin < 0 || dm.endstop_close_pin < 0)
            vr.add("dome.endstop_open_pin", "both endstop pins are required");
    }
    inPin(dm.endstop_open_pin, "endstop_open_pin");
    inPin(dm.endstop_close_pin, "endstop_close_pin");
    inPin(dm.button_open_pin, "button_open_pin");
    inPin(dm.button_close_pin, "button_close_pin");
    inPin(dm.button_stop_pin, "button_stop_pin");
    outPin(dm.beacon_pin, "beacon_pin");

    // Timing bounds
    rangeU(vr, "dome.move_timeout_ms", dm.move_timeout_ms, 5000, 600000);
    rangeU(vr, "dome.reversal_ms", dm.reversal_ms, 100, 30000);
    rangeU(vr, "dome.debounce_ms", dm.debounce_ms, 5, 500);
    rangeU(vr, "dome.retry_pause_ms", dm.retry_pause_ms, 100, 30000);
    rangeU(vr, "dome.prewarn_ms", dm.prewarn_ms, 0, 30000);
    rangeU(vr, "dome.min_travel_ms", dm.min_travel_ms, 0, 300000);
    if (dm.min_travel_ms >= dm.move_timeout_ms) vr.add("dome.min_travel_ms", "must be below move_timeout_ms");
    rangeU(vr, "dome.endstop_release_ms", dm.endstop_release_ms, 500, 300000);
    rangeU(vr, "dome.override_expiry_s", dm.override_expiry_s, 60, 86400);
    rangeU(vr, "dome.stale_safety_ms", dm.stale_safety_ms, 5000, 600000);
    if (dm.stale_safety_ms < 2UL * hw.measure_interval_ms)
        vr.add("dome.stale_safety_ms", "must be at least 2x measure_interval_ms");
    rangeU(vr, "dome.boot_grace_ms", dm.boot_grace_ms, 0, 600000);
    rangeU(vr, "dome.supervisor_backoff_ms", dm.supervisor_backoff_ms, 1000, 3600000);
    rangeU(vr, "dome.supervisor_max_attempts", dm.supervisor_max_attempts, 1, 10);

    // H-bridge parameters
    rangeU(vr, "dome.hb_max_duty_pct", dm.hb_max_duty_pct, 10, 100);
    rangeU(vr, "dome.hb_pwm_freq", dm.hb_pwm_freq, 1000, 40000);
    rangeU(vr, "dome.hb_ramp_ms", dm.hb_ramp_ms, 0, 10000);
    if (dm.hb_overcurrent_raw != 0 && !inRangeU(dm.hb_overcurrent_raw, 100, 4095))
        vr.add("dome.hb_overcurrent_raw", "must be 0 or 100..4095");
    rangeU(vr, "dome.hb_blanking_ms", dm.hb_blanking_ms, 0, 5000);
}

void validatePinConflicts(const Settings& s, ValidationResult& vr)
{
    struct PinUse { int pin; const char* name; };
    PinUse uses[24];
    size_t n = 0;
    auto add = [&](int pin, const char* name) { if (pin >= 0 && n < sizeof(uses) / sizeof(uses[0])) uses[n++] = {pin, name}; };

    const DomeConfig& dm = s.dome;
    if (dm.driver_type == 1) {
        add(dm.hb_rpwm_pin, "dome.hb_rpwm_pin");
        add(dm.hb_lpwm_pin, "dome.hb_lpwm_pin");
        add(dm.hb_en_pin, "dome.hb_en_pin");
        add(dm.hb_is_r_pin, "dome.hb_is_r_pin");
        add(dm.hb_is_l_pin, "dome.hb_is_l_pin");
    } else if (dm.driver_type == 2) {
        add(dm.gate_pin, "dome.gate_pin");
    }
    add(dm.endstop_open_pin, "dome.endstop_open_pin");
    add(dm.endstop_close_pin, "dome.endstop_close_pin");
    add(dm.button_open_pin, "dome.button_open_pin");
    add(dm.button_close_pin, "dome.button_close_pin");
    add(dm.button_stop_pin, "dome.button_stop_pin");
    add(dm.beacon_pin, "dome.beacon_pin");
    add(s.hardware.i2c_sda, "hardware.i2c_sda");
    add(s.hardware.i2c_scl, "hardware.i2c_scl");
    add(s.hardware.wifi_led_pin, "hardware.wifi_led_pin");

    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (uses[i].pin == uses[j].pin)
                vr.add(uses[j].name, fmt("GPIO%ld used twice (", uses[i].pin) + uses[i].name + " and " + uses[j].name + ")");
}

void validateSettings(const Settings& s, ValidationResult& vr)
{
    validateHardware(s.hardware, vr);
    validateSafety(s.safety, vr);
    validateMqtt(s.mqtt, vr);
    validateDome(s.dome, s.hardware, vr);
    validatePinConflicts(s, vr);
}

} // namespace settingscore
