#include "SettingsTypes.h"
#include <string.h>
#include "Config.h"

static void copyStr(char* dst, size_t n, const char* src)
{
    size_t l = strlen(src);
    if (l >= n) l = n - 1;
    memcpy(dst, src, l);
    dst[l] = '\0';
}

void settingsApplyDefaults(Settings& s)
{
    memset(&s, 0, sizeof(s));

    HardwareConfig& hw = s.hardware;
    hw.i2c_sda = DEFAULT_I2C_SDA;
    hw.i2c_scl = DEFAULT_I2C_SCL;
    hw.bme280_addr = DEFAULT_BME280_ADDR;
    hw.mlx90614_addr = DEFAULT_MLX90614_ADDR;
    hw.tsl2591_enabled = DEFAULT_TSL2591_ENABLED;
    hw.wifi_led_pin = DEFAULT_WIFI_LED_PIN;
    hw.measure_interval_ms = DEFAULT_MEASURE_INTERVAL_MS;
    copyStr(hw.hostname, sizeof(hw.hostname), DEFAULT_HOSTNAME);
    copyStr(hw.ntp_server, sizeof(hw.ntp_server), DEFAULT_NTP_SERVER);
    hw.sqm_offset = DEFAULT_SQM_OFFSET;
    hw.ap_password[0] = '\0';

    DomeConfig& d = s.dome;
    d.driver_type        = DEFAULT_DOME_DRIVER_TYPE;
    d.endstop_open_pin   = DEFAULT_DOME_ENDSTOP_OPEN_PIN;
    d.endstop_close_pin  = DEFAULT_DOME_ENDSTOP_CLOSE_PIN;
    d.endstop_active_low = DEFAULT_DOME_ENDSTOP_ACTIVE_LOW;
    d.hb_rpwm_pin        = DEFAULT_HB_RPWM_PIN;
    d.hb_lpwm_pin        = DEFAULT_HB_LPWM_PIN;
    d.hb_en_pin          = DEFAULT_HB_EN_PIN;
    d.hb_is_r_pin        = DEFAULT_HB_IS_R_PIN;
    d.hb_is_l_pin        = DEFAULT_HB_IS_L_PIN;
    d.hb_pwm_freq        = DEFAULT_HB_PWM_FREQ;
    d.hb_ramp_ms         = DEFAULT_HB_RAMP_MS;
    d.hb_max_duty_pct    = DEFAULT_HB_MAX_DUTY_PCT;
    d.hb_overcurrent_raw = DEFAULT_HB_OVERCURRENT_RAW;
    d.hb_blanking_ms     = DEFAULT_HB_BLANKING_MS;
    d.gate_pin           = DEFAULT_GATE_PIN;
    d.gate_active_low    = DEFAULT_GATE_ACTIVE_LOW;
    d.button_open_pin    = DEFAULT_BUTTON_OPEN_PIN;
    d.button_close_pin   = DEFAULT_BUTTON_CLOSE_PIN;
    d.button_stop_pin    = DEFAULT_BUTTON_STOP_PIN;
    d.beacon_pin         = DEFAULT_BEACON_PIN;
    d.beacon_active_high = DEFAULT_BEACON_ACTIVE_HIGH;
    d.move_timeout_ms    = DEFAULT_DOME_MOVE_TIMEOUT_MS;
    d.reversal_ms        = DEFAULT_DOME_REVERSAL_MS;
    d.debounce_ms        = DEFAULT_DOME_DEBOUNCE_MS;
    d.retry_pause_ms     = DEFAULT_DOME_RETRY_PAUSE_MS;
    d.prewarn_ms         = DEFAULT_DOME_PREWARN_MS;
    d.min_travel_ms      = DEFAULT_DOME_MIN_TRAVEL_MS;
    d.endstop_release_ms = DEFAULT_DOME_ENDSTOP_RELEASE_MS;
    d.override_expiry_s  = DEFAULT_DOME_OVERRIDE_EXPIRY_S;
    d.stale_safety_ms    = DEFAULT_DOME_STALE_SAFETY_MS;
    d.boot_grace_ms      = DEFAULT_DOME_BOOT_GRACE_MS;
    d.supervisor_backoff_ms = DEFAULT_DOME_SUP_BACKOFF_MS;
    d.supervisor_max_attempts = DEFAULT_DOME_SUP_MAX_ATTEMPTS;
    d.last_state         = 4;  // Error
    d.unique_id[0]       = '\0';

    SafetyConfig& sf = s.safety;
    sf.temperature = { DEFAULT_TEMP_ARM, DEFAULT_TEMP_DISARM, DEFAULT_TEMP_WEIGHT, true, DEFAULT_TEMP_VETO };
    sf.sky_temp    = { DEFAULT_SKY_ARM, DEFAULT_SKY_DISARM, DEFAULT_SKY_WEIGHT, true, DEFAULT_SKY_VETO };
    sf.humidity    = { DEFAULT_HUMID_ARM, DEFAULT_HUMID_DISARM, DEFAULT_HUMID_WEIGHT, true, DEFAULT_HUMID_VETO };
    sf.dew_margin  = { DEFAULT_DEW_ARM, DEFAULT_DEW_DISARM, DEFAULT_DEW_WEIGHT, true, DEFAULT_DEW_VETO };
    sf.delay_to_open_s = DEFAULT_DELAY_TO_OPEN;
    sf.delay_to_close_s = DEFAULT_DELAY_TO_CLOSE;
    sf.trend_window_s = DEFAULT_TREND_WINDOW_S;
    sf.trend_threshold = DEFAULT_TREND_THRESHOLD;
    sf.sky_trend_threshold = DEFAULT_SKY_TREND_THRESHOLD;
    sf.stale_min_ms = DEFAULT_STALE_MIN_MS;
    sf.stale_interval_factor = DEFAULT_STALE_INTERVAL_FACTOR;

    MqttConfig& mq = s.mqtt;
    mq.enabled = false;
    mq.broker[0] = '\0';
    mq.port = DEFAULT_MQTT_PORT;
    mq.username[0] = '\0';
    mq.password[0] = '\0';
    copyStr(mq.topic_prefix, sizeof(mq.topic_prefix), DEFAULT_MQTT_TOPIC);
    mq.publish_interval_ms = DEFAULT_MQTT_INTERVAL;
}
