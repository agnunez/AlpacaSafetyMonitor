#pragma once

// Compile-time defaults -- all overridable at runtime via web UI + SettingsManager

// Device identity
#define DEFAULT_HOSTNAME        "alpaca_esp32"
#define DEFAULT_NTP_SERVER      "pool.ntp.org"   // "" disables NTP
#define DEFAULT_DEVICE_NAME     "AlpacaESP32driver"

// ASCOM Alpaca ports
#define ALPACA_UDP_PORT         32227
#define ALPACA_TCP_PORT         80

// I2C defaults
#define DEFAULT_I2C_SDA         22
#define DEFAULT_I2C_SCL         21
#define DEFAULT_BME280_ADDR     0x76
#define DEFAULT_MLX90614_ADDR   0x5A
#define DEFAULT_TSL2591_ADDR    0x29
#define DEFAULT_TSL2591_ENABLED false     // optional SQM light sensor (reboot to apply)

// GPIO defaults
#define DEFAULT_WIFI_LED_PIN    23

// Dome (roll-off roof) defaults
// driver_type: 0 = None (unconfigured), 1 = H-bridge (BTS7960), 2 = gate/garage kit (level input)
#define DEFAULT_DOME_DRIVER_TYPE        0
#define DEFAULT_DOME_ENDSTOP_OPEN_PIN   32
#define DEFAULT_DOME_ENDSTOP_CLOSE_PIN  33
// NC microswitch to GND + pull-up: contact opens when the limit is reached,
// so the pin reads HIGH = limit reached (a broken wire also reads "reached").
// Set true only for NO switches to GND (pin LOW = limit reached).
#define DEFAULT_DOME_ENDSTOP_ACTIVE_LOW false

// H-bridge (BTS7960 / IBT-2) back-end
#define DEFAULT_HB_RPWM_PIN             25    // open direction
#define DEFAULT_HB_LPWM_PIN             26    // close direction
#define DEFAULT_HB_EN_PIN               27    // R_EN + L_EN tied
#define DEFAULT_HB_IS_R_PIN             34    // current sense, ADC1 input-only (-1 disables)
#define DEFAULT_HB_IS_L_PIN             35
#define DEFAULT_HB_PWM_FREQ             20000
#define DEFAULT_HB_RAMP_MS              1500
#define DEFAULT_HB_MAX_DUTY_PCT         100
#define DEFAULT_HB_OVERCURRENT_RAW      2500  // ADC raw (0-4095); 0 disables
#define DEFAULT_HB_BLANKING_MS          300

// Gate-kit (single level input: ON = open, OFF = close)
#define DEFAULT_GATE_PIN                25
#define DEFAULT_GATE_ACTIVE_LOW         true

// Local buttons (-1 disables)
#define DEFAULT_BUTTON_OPEN_PIN         39
#define DEFAULT_BUTTON_CLOSE_PIN        36
#define DEFAULT_BUTTON_STOP_PIN         4     // wired NC: HIGH = pressed / wire broken

// Beacon / buzzer (-1 disables)
#define DEFAULT_BEACON_PIN              13
#define DEFAULT_BEACON_ACTIVE_HIGH      true

// Dome motion timeouts (milliseconds)
#define DEFAULT_DOME_MOVE_TIMEOUT_MS    60000
#define DEFAULT_DOME_REVERSAL_MS        1500
#define DEFAULT_DOME_DEBOUNCE_MS        40
#define DEFAULT_DOME_RETRY_PAUSE_MS     1500
#define DEFAULT_DOME_PREWARN_MS         3000
#define DEFAULT_DOME_MIN_TRAVEL_MS      5000
#define DEFAULT_DOME_ENDSTOP_RELEASE_MS 5000
#define DEFAULT_DOME_OVERRIDE_EXPIRY_S  1800

// Roof supervisor (automatic close on unsafe / stale / unknown safety)
#define DEFAULT_DOME_STALE_SAFETY_MS    30000   // verdict older than this counts as UNSAFE
#define DEFAULT_DOME_BOOT_GRACE_MS      90000   // no automatic action while verdict still unknown
#define DEFAULT_DOME_SUP_BACKOFF_MS     60000   // wait between automatic close retries
#define DEFAULT_DOME_SUP_MAX_ATTEMPTS   3

// Measurement
#define DEFAULT_MEASURE_INTERVAL_MS 5000  // minimum 3000

// Safety thresholds with hysteresis
#define DEFAULT_TEMP_ARM        1.0f     // safe when ambient > this
#define DEFAULT_TEMP_DISARM     0.0f     // unsafe when ambient < this
#define DEFAULT_TEMP_WEIGHT     1.0f
#define DEFAULT_TEMP_VETO       false

#define DEFAULT_SKY_ARM         -16.0f   // safe when sky temp < this (clear sky)
#define DEFAULT_SKY_DISARM      -15.0f   // unsafe when sky temp > this (cloudy)
#define DEFAULT_SKY_WEIGHT      1.0f
#define DEFAULT_SKY_VETO        true

#define DEFAULT_HUMID_ARM       85.0f    // safe when humidity < this
#define DEFAULT_HUMID_DISARM    90.0f    // unsafe when humidity > this
#define DEFAULT_HUMID_WEIGHT    1.0f
#define DEFAULT_HUMID_VETO      false

#define DEFAULT_DEW_ARM         6.0f     // safe when (temp - dewpoint) > this
#define DEFAULT_DEW_DISARM      5.0f     // unsafe when (temp - dewpoint) < this
#define DEFAULT_DEW_WEIGHT      1.0f
#define DEFAULT_DEW_VETO        false

#define DEFAULT_DELAY_TO_OPEN   1200.0f  // seconds before opening after unsafe
#define DEFAULT_DELAY_TO_CLOSE  120.0f   // seconds before closing after safe->unsafe

// Trend analysis
#define DEFAULT_TREND_WINDOW_S  300.0f   // 5-minute window
#define DEFAULT_TREND_THRESHOLD 5.0f     // %RH/min humidity rise that triggers unsafe
#define DEFAULT_SKY_TREND_THRESHOLD 1.0f // degC/min sky temperature rise that triggers unsafe

// Sensor data freshness: a reading is stale after max(STALE_MIN_MS, FACTOR x measure interval)
#define DEFAULT_STALE_MIN_MS          60000
#define DEFAULT_STALE_INTERVAL_FACTOR 3

// TSL2591 sky quality (SQM) calibration offset, mag/arcsec^2
#define DEFAULT_SQM_OFFSET      0.0f

// Setup access point password (WPA2, >= 8 chars; "" = open AP). Applied on FRESH devices only;
// devices migrated from v1 keep an open AP so existing users are not locked out.
#define DEFAULT_AP_PASSWORD     "alpaca-setup"

// MQTT defaults
#define DEFAULT_MQTT_PORT       1883
#define DEFAULT_MQTT_TOPIC      "observatory/safety"
#define DEFAULT_MQTT_INTERVAL   30000    // publish every 30s

// WiFi
#define MAX_WIFI_NETWORKS       3
#define WIFI_CONNECT_TIMEOUT_MS 15000
#define WIFI_BOOT_BUTTON_PIN    0
#define WIFI_LONG_PRESS_MS      3000
