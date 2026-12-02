#include "SettingsSanitizer.h"
#include <string.h>
#include "SettingsValidator.h"

namespace settingscore {

namespace {

typedef void (*ResetFn)(Settings&, const Settings&);

struct FieldRef {
    const char* name;
    ResetFn     reset;
};

#define RF(NAME, MEMBER) { NAME, [](Settings& s, const Settings& d) { memcpy(&s.MEMBER, &d.MEMBER, sizeof(s.MEMBER)); } }

const FieldRef kFields[] = {
    RF("hardware.hostname", hardware.hostname),
    RF("hardware.ntp_server", hardware.ntp_server),
    RF("hardware.i2c_sda", hardware.i2c_sda),
    RF("hardware.i2c_scl", hardware.i2c_scl),
    RF("hardware.wifi_led_pin", hardware.wifi_led_pin),
    RF("hardware.bme280_addr", hardware.bme280_addr),
    RF("hardware.mlx90614_addr", hardware.mlx90614_addr),
    RF("hardware.measure_interval_ms", hardware.measure_interval_ms),
    RF("hardware.sqm_offset", hardware.sqm_offset),
    RF("hardware.ap_password", hardware.ap_password),

    RF("safety.temperature.arm", safety.temperature.arm_value),
    RF("safety.temperature.disarm", safety.temperature.disarm_value),
    RF("safety.temperature.weight", safety.temperature.weight),
    RF("safety.sky_temp.arm", safety.sky_temp.arm_value),
    RF("safety.sky_temp.disarm", safety.sky_temp.disarm_value),
    RF("safety.sky_temp.weight", safety.sky_temp.weight),
    RF("safety.humidity.arm", safety.humidity.arm_value),
    RF("safety.humidity.disarm", safety.humidity.disarm_value),
    RF("safety.humidity.weight", safety.humidity.weight),
    RF("safety.dew_margin.arm", safety.dew_margin.arm_value),
    RF("safety.dew_margin.disarm", safety.dew_margin.disarm_value),
    RF("safety.dew_margin.weight", safety.dew_margin.weight),
    RF("safety.delay_to_open_s", safety.delay_to_open_s),
    RF("safety.delay_to_close_s", safety.delay_to_close_s),
    RF("safety.trend_window_s", safety.trend_window_s),
    RF("safety.trend_threshold", safety.trend_threshold),
    RF("safety.sky_trend_threshold", safety.sky_trend_threshold),
    RF("safety.stale_min_ms", safety.stale_min_ms),
    RF("safety.stale_interval_factor", safety.stale_interval_factor),

    RF("mqtt.broker", mqtt.broker),
    RF("mqtt.port", mqtt.port),
    RF("mqtt.username", mqtt.username),
    RF("mqtt.password", mqtt.password),
    RF("mqtt.topic_prefix", mqtt.topic_prefix),
    RF("mqtt.publish_interval_ms", mqtt.publish_interval_ms),

    RF("dome.driver_type", dome.driver_type),
    RF("dome.endstop_open_pin", dome.endstop_open_pin),
    RF("dome.endstop_close_pin", dome.endstop_close_pin),
    RF("dome.hb_rpwm_pin", dome.hb_rpwm_pin),
    RF("dome.hb_lpwm_pin", dome.hb_lpwm_pin),
    RF("dome.hb_en_pin", dome.hb_en_pin),
    RF("dome.hb_is_r_pin", dome.hb_is_r_pin),
    RF("dome.hb_is_l_pin", dome.hb_is_l_pin),
    RF("dome.hb_pwm_freq", dome.hb_pwm_freq),
    RF("dome.hb_ramp_ms", dome.hb_ramp_ms),
    RF("dome.hb_max_duty_pct", dome.hb_max_duty_pct),
    RF("dome.hb_overcurrent_raw", dome.hb_overcurrent_raw),
    RF("dome.hb_blanking_ms", dome.hb_blanking_ms),
    RF("dome.gate_pin", dome.gate_pin),
    RF("dome.button_open_pin", dome.button_open_pin),
    RF("dome.button_close_pin", dome.button_close_pin),
    RF("dome.button_stop_pin", dome.button_stop_pin),
    RF("dome.beacon_pin", dome.beacon_pin),
    RF("dome.move_timeout_ms", dome.move_timeout_ms),
    RF("dome.reversal_ms", dome.reversal_ms),
    RF("dome.debounce_ms", dome.debounce_ms),
    RF("dome.retry_pause_ms", dome.retry_pause_ms),
    RF("dome.prewarn_ms", dome.prewarn_ms),
    RF("dome.min_travel_ms", dome.min_travel_ms),
    RF("dome.endstop_release_ms", dome.endstop_release_ms),
    RF("dome.override_expiry_s", dome.override_expiry_s),
    RF("dome.stale_safety_ms", dome.stale_safety_ms),
    RF("dome.boot_grace_ms", dome.boot_grace_ms),
    RF("dome.supervisor_backoff_ms", dome.supervisor_backoff_ms),
    RF("dome.supervisor_max_attempts", dome.supervisor_max_attempts),
};

void note(std::vector<std::string>& changed, const std::string& name)
{
    for (const std::string& n : changed) if (n == name) return;
    changed.push_back(name);
}

// Resets the whole section except secrets / identity
void resetSection(Settings& s, const Settings& d, const std::string& section)
{
    if (section == "hardware") {
        char ap[sizeof(s.hardware.ap_password)];
        memcpy(ap, s.hardware.ap_password, sizeof(ap));
        s.hardware = d.hardware;
        memcpy(s.hardware.ap_password, ap, sizeof(ap));
    } else if (section == "safety") {
        s.safety = d.safety;
    } else if (section == "mqtt") {
        char pw[sizeof(s.mqtt.password)];
        memcpy(pw, s.mqtt.password, sizeof(pw));
        s.mqtt = d.mqtt;
        memcpy(s.mqtt.password, pw, sizeof(pw));
    } else if (section == "dome") {
        char uid[sizeof(s.dome.unique_id)];
        memcpy(uid, s.dome.unique_id, sizeof(uid));
        uint8_t last = s.dome.last_state;
        s.dome = d.dome;
        memcpy(s.dome.unique_id, uid, sizeof(uid));
        s.dome.last_state = last;
    }
}

} // namespace

size_t sanitizeSettings(Settings& s, std::vector<std::string>& changed)
{
    Settings def;
    settingsApplyDefaults(def);
    const size_t before = changed.size();

    for (int pass = 0; pass < 6; pass++) {
        ValidationResult vr;
        validateSettings(s, vr);
        if (vr.ok()) return changed.size() - before;

        bool progress = false;
        for (const FieldError& e : vr.errors()) {
            // Dependent / special cases first
            if (e.field == "dome.stale_safety_ms") {
                uint32_t want = 2UL * s.hardware.measure_interval_ms;
                if (want < def.dome.stale_safety_ms) want = def.dome.stale_safety_ms;
                if (want > 600000UL) {                       // interval itself is the problem
                    s.hardware.measure_interval_ms = def.hardware.measure_interval_ms;
                    note(changed, "hardware.measure_interval_ms");
                    want = def.dome.stale_safety_ms;
                }
                s.dome.stale_safety_ms = want;
                note(changed, e.field);
                progress = true;
                continue;
            }
            if (e.field == "mqtt.broker" && s.mqtt.enabled && s.mqtt.broker[0] == '\0') {
                s.mqtt.enabled = false;
                note(changed, e.field);
                progress = true;
                continue;
            }
            for (const FieldRef& f : kFields) {
                if (e.field == f.name) {
                    f.reset(s, def);
                    note(changed, e.field);
                    progress = true;
                    break;
                }
            }
        }
        if (!progress) break;
    }

    // Anything still invalid: reset the offending sections wholesale
    ValidationResult vr;
    validateSettings(s, vr);
    for (const FieldError& e : vr.errors()) {
        size_t dot = e.field.find('.');
        std::string section = (dot == std::string::npos) ? e.field : e.field.substr(0, dot);
        resetSection(s, def, section);
        note(changed, section + " (section reset)");
    }
    return changed.size() - before;
}

} // namespace settingscore
