#pragma once
// Plain-data settings structures (pure C++14, no Arduino): shared by SettingsManager (device),
// the central validator and the v1 -> v2 migration mapping (native tests).
#include <stdint.h>

struct HardwareConfig {
    int8_t  i2c_sda;
    int8_t  i2c_scl;
    uint8_t bme280_addr;
    uint8_t mlx90614_addr;
    bool    tsl2591_enabled;        // optional SQM sensor (reboot to apply)
    int8_t  wifi_led_pin;
    uint32_t measure_interval_ms;
    char    hostname[33];
    char    ntp_server[64];         // "" = NTP disabled; hostname / IP of the time server
    float   sqm_offset;             // SQM calibration offset (mag/arcsec^2)
    char    ap_password[65];        // SECRET (NVS only, never in config.json); "" = open setup AP
};

struct DomeConfig {
    // Driver back-end (change applied after reboot)
    uint8_t driver_type;            // DriverType: 0 None, 1 HBridge, 2 GateLevel
    // Endstops
    int8_t  endstop_open_pin;
    int8_t  endstop_close_pin;
    bool    endstop_active_low;     // true = NC switch to GND
    // H-bridge (BTS7960)
    int8_t  hb_rpwm_pin;
    int8_t  hb_lpwm_pin;
    int8_t  hb_en_pin;
    int8_t  hb_is_r_pin;
    int8_t  hb_is_l_pin;
    uint32_t hb_pwm_freq;
    uint32_t hb_ramp_ms;
    uint8_t hb_max_duty_pct;
    uint16_t hb_overcurrent_raw;    // 0 = disabled
    uint32_t hb_blanking_ms;
    // Gate-level kit
    int8_t  gate_pin;
    bool    gate_active_low;
    // Local buttons / beacon
    int8_t  button_open_pin;
    int8_t  button_close_pin;
    int8_t  button_stop_pin;
    int8_t  beacon_pin;
    bool    beacon_active_high;
    // Timing (ms)
    uint32_t move_timeout_ms;
    uint32_t reversal_ms;
    uint32_t debounce_ms;
    uint32_t retry_pause_ms;
    uint32_t prewarn_ms;
    uint32_t min_travel_ms;
    uint32_t endstop_release_ms;
    uint32_t override_expiry_s;
    // Supervisor
    uint32_t stale_safety_ms;
    uint32_t boot_grace_ms;
    uint32_t supervisor_backoff_ms;
    uint32_t supervisor_max_attempts;
    // Identity / boot hint (NVS only, never in config.json, never imported)
    uint8_t last_state;             // ShutterStatus enum value (boot hint, logging only)
    char    unique_id[33];          // 32-hex char UUID, generated on first boot
};

struct SafetyThreshold {
    float arm_value;        // transition to safe
    float disarm_value;     // transition to unsafe
    float weight;           // 0.0 to 1.0
    bool  enabled;
    bool  veto;             // when true, this metric being unsafe forces UNSAFE
};

struct SafetyConfig {
    SafetyThreshold temperature;
    SafetyThreshold sky_temp;
    SafetyThreshold humidity;
    SafetyThreshold dew_margin;
    float delay_to_open_s;
    float delay_to_close_s;
    float trend_window_s;
    float trend_threshold;          // humidity rise, %RH / min
    float sky_trend_threshold;      // sky temperature rise, degC / min
    uint32_t stale_min_ms;          // sensor data stale after max(stale_min_ms, factor x interval)
    uint8_t  stale_interval_factor;
};

struct MqttConfig {
    bool     enabled;
    char     broker[65];
    uint16_t port;
    char     username[33];
    char     password[65];          // SECRET (NVS only, never in config.json)
    char     topic_prefix[65];
    uint32_t publish_interval_ms;
};

// Whole application configuration (all sections).
struct Settings {
    HardwareConfig hardware;
    DomeConfig     dome;
    SafetyConfig   safety;
    MqttConfig     mqtt;
};

constexpr int kSettingsSchemaVersion = 2;

// Resets every field to the compile-time defaults of Config.h (identity fields cleared).
void settingsApplyDefaults(Settings& s);
