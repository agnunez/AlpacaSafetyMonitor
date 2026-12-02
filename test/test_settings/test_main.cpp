// Native tests for SettingsCore: validator, v1 -> v2 migration mapping, auth throttle.
#include <unity.h>
#include <math.h>
#include <string.h>
#include "SettingsTypes.h"
#include "SettingsValidator.h"
#include "SettingsMigration.h"
#include "AuthThrottle.h"
#include "SettingsSanitizer.h"

using namespace settingscore;

void setUp(void) {}
void tearDown(void) {}

static Settings defaults()
{
    Settings s;
    settingsApplyDefaults(s);
    return s;
}

static ValidationResult check(const Settings& s)
{
    ValidationResult vr;
    validateSettings(s, vr);
    return vr;
}

// ---- validator -----------------------------------------------------------------------
void test_defaults_are_valid()
{
    ValidationResult vr = check(defaults());
    TEST_ASSERT_TRUE_MESSAGE(vr.ok(), vr.summary().c_str());
}

void test_weight_out_of_range()
{
    Settings s = defaults();
    s.safety.sky_temp.weight = 1.5f;
    ValidationResult vr = check(s);
    TEST_ASSERT_EQUAL(1, (int)vr.count());
    TEST_ASSERT_TRUE(vr.has("safety.sky_temp.weight"));
    TEST_ASSERT_EQUAL_STRING("must be 0..1", vr.errors()[0].message.c_str());
    s.safety.sky_temp.weight = -0.1f;
    TEST_ASSERT_TRUE(check(s).has("safety.sky_temp.weight"));
    s.safety.sky_temp.weight = 0.0f;
    TEST_ASSERT_TRUE(check(s).ok());
}

void test_non_finite_values()
{
    Settings s = defaults();
    s.safety.temperature.arm_value = NAN;
    s.safety.humidity.disarm_value = INFINITY;
    s.safety.dew_margin.weight = NAN;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("safety.temperature.arm"));
    TEST_ASSERT_TRUE(vr.has("safety.humidity.disarm"));
    TEST_ASSERT_TRUE(vr.has("safety.dew_margin.weight"));
}

void test_delays_and_trend_window()
{
    Settings s = defaults();
    s.safety.delay_to_open_s = -1;
    s.safety.delay_to_close_s = 86401;
    s.safety.trend_window_s = 59;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("safety.delay_to_open_s"));
    TEST_ASSERT_TRUE(vr.has("safety.delay_to_close_s"));
    TEST_ASSERT_TRUE(vr.has("safety.trend_window_s"));
    s = defaults();
    s.safety.delay_to_open_s = 0;
    s.safety.delay_to_close_s = 86400;
    s.safety.trend_window_s = 60;
    TEST_ASSERT_TRUE(check(s).ok());
    s.safety.trend_window_s = 3600;
    TEST_ASSERT_TRUE(check(s).ok());
    s.safety.trend_window_s = 3601;
    TEST_ASSERT_TRUE(check(s).has("safety.trend_window_s"));
}

void test_trend_thresholds_positive()
{
    Settings s = defaults();
    s.safety.trend_threshold = 0;
    s.safety.sky_trend_threshold = -1;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("safety.trend_threshold"));
    TEST_ASSERT_TRUE(vr.has("safety.sky_trend_threshold"));
}

void test_stale_limits()
{
    Settings s = defaults();
    s.safety.stale_min_ms = 1000;
    s.safety.stale_interval_factor = 0;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("safety.stale_min_ms"));
    TEST_ASSERT_TRUE(vr.has("safety.stale_interval_factor"));
}

void test_mqtt_rules()
{
    Settings s = defaults();
    s.mqtt.port = 0;
    s.mqtt.publish_interval_ms = 4999;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("mqtt.port"));
    TEST_ASSERT_TRUE(vr.has("mqtt.publish_interval_ms"));
    s = defaults();
    s.mqtt.port = 65535;
    s.mqtt.publish_interval_ms = 5000;
    TEST_ASSERT_TRUE(check(s).ok());
    s.mqtt.enabled = true;                       // enabled without broker
    TEST_ASSERT_TRUE(check(s).has("mqtt.broker"));
    strcpy(s.mqtt.broker, "mqtt.local");
    TEST_ASSERT_TRUE(check(s).ok());
    memset(s.mqtt.broker, 'a', sizeof(s.mqtt.broker));   // not terminated: too long
    TEST_ASSERT_TRUE(check(s).has("mqtt.broker"));
}

void test_hardware_rules()
{
    Settings s = defaults();
    s.hardware.i2c_sda = -1;
    s.hardware.measure_interval_ms = 1000;
    s.hardware.hostname[0] = '\0';
    s.hardware.sqm_offset = NAN;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("hardware.i2c_sda"));
    TEST_ASSERT_TRUE(vr.has("hardware.measure_interval_ms"));
    TEST_ASSERT_TRUE(vr.has("hardware.hostname"));
    TEST_ASSERT_TRUE(vr.has("hardware.sqm_offset"));
    s = defaults();
    strcpy(s.hardware.hostname, "bad host!");
    TEST_ASSERT_TRUE(check(s).has("hardware.hostname"));
    s = defaults();
    s.hardware.mlx90614_addr = s.hardware.bme280_addr;
    TEST_ASSERT_TRUE(check(s).has("hardware.mlx90614_addr"));
}

void test_ap_password_rules()
{
    Settings s = defaults();
    strcpy(s.hardware.ap_password, "short");
    TEST_ASSERT_TRUE(check(s).has("hardware.ap_password"));
    strcpy(s.hardware.ap_password, "longenough");
    TEST_ASSERT_TRUE(check(s).ok());
    s.hardware.ap_password[0] = '\0';            // open AP is allowed
    TEST_ASSERT_TRUE(check(s).ok());
}

void test_api_key_rules()
{
    ValidationResult vr;
    validateApiKey("", vr);
    validateApiKey("0123456789012345678901234567890a", vr);   // 32
    TEST_ASSERT_TRUE(vr.ok());
    validateApiKey("0123456789012345678901234567890ab", vr);  // 33
    TEST_ASSERT_TRUE(vr.has("hardware.api_key"));
}

void test_dome_pin_rules_kept()
{
    Settings s = defaults();
    s.dome.driver_type = 1;
    s.dome.hb_rpwm_pin = 34;                     // input-only pin as output
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("dome.hb_rpwm_pin"));

    s = defaults();
    s.dome.driver_type = 1;
    s.dome.hb_en_pin = -1;
    TEST_ASSERT_TRUE(check(s).has("dome.hb_rpwm_pin"));

    s = defaults();
    s.dome.driver_type = 2;
    s.dome.gate_pin = -1;
    TEST_ASSERT_TRUE(check(s).has("dome.gate_pin"));

    s = defaults();
    s.dome.driver_type = 1;
    s.dome.endstop_open_pin = -1;
    TEST_ASSERT_TRUE(check(s).has("dome.endstop_open_pin"));

    s = defaults();
    s.dome.driver_type = 1;
    TEST_ASSERT_TRUE(check(s).ok());             // default H-bridge wiring is valid
}

void test_dome_timing_rules_kept()
{
    Settings s = defaults();
    s.dome.move_timeout_ms = 1000;
    s.dome.debounce_ms = 1;
    s.dome.supervisor_max_attempts = 11;
    s.dome.hb_max_duty_pct = 5;
    s.dome.hb_overcurrent_raw = 50;
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("dome.move_timeout_ms"));
    TEST_ASSERT_TRUE(vr.has("dome.debounce_ms"));
    TEST_ASSERT_TRUE(vr.has("dome.supervisor_max_attempts"));
    TEST_ASSERT_TRUE(vr.has("dome.hb_max_duty_pct"));
    TEST_ASSERT_TRUE(vr.has("dome.hb_overcurrent_raw"));

    s = defaults();
    s.dome.min_travel_ms = s.dome.move_timeout_ms;
    TEST_ASSERT_TRUE(check(s).has("dome.min_travel_ms"));

    s = defaults();
    s.hardware.measure_interval_ms = 20000;      // stale_safety_ms (30000) < 2 x interval
    TEST_ASSERT_TRUE(check(s).has("dome.stale_safety_ms"));
}

void test_pin_conflicts_across_sections()
{
    Settings s = defaults();
    s.hardware.wifi_led_pin = s.dome.beacon_pin;           // LED vs beacon
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE(vr.has("hardware.wifi_led_pin"));

    s = defaults();
    s.dome.button_stop_pin = s.hardware.i2c_scl;           // button vs I2C
    TEST_ASSERT_TRUE(check(s).has("dome.button_stop_pin") || check(s).count() > 0);
    TEST_ASSERT_FALSE(check(s).ok());

    s = defaults();
    s.dome.endstop_close_pin = s.dome.endstop_open_pin;    // roof vs roof
    TEST_ASSERT_FALSE(check(s).ok());

    s = defaults();                                        // unused driver pins do not collide
    s.dome.hb_rpwm_pin = s.hardware.i2c_sda;
    TEST_ASSERT_TRUE(check(s).ok());
    s.dome.driver_type = 1;
    TEST_ASSERT_FALSE(check(s).ok());
}

void test_multiple_errors_collected()
{
    Settings s = defaults();
    s.safety.temperature.weight = 2;
    s.safety.humidity.weight = 2;
    s.mqtt.port = 0;
    ValidationResult vr = check(s);
    TEST_ASSERT_EQUAL(3, (int)vr.count());
}

// ---- migration -----------------------------------------------------------------------
static V1Inputs v1()
{
    V1Inputs in;
    memset(&in, 0, sizeof(in));
    settingsApplyDefaults(in.fromJson);
    Settings d; settingsApplyDefaults(d);
    in.nvsDome = d.dome;
    return in;
}

void test_migration_keeps_json_values()
{
    V1Inputs in = v1();
    in.fromJson.hardware.i2c_sda = 18;
    in.fromJson.safety.sky_temp.arm_value = -20.5f;
    in.fromJson.mqtt.port = 8883;
    V1Result out;
    migrateV1ToV2(in, out);
    TEST_ASSERT_EQUAL(18, out.settings.hardware.i2c_sda);
    TEST_ASSERT_EQUAL_FLOAT(-20.5f, out.settings.safety.sky_temp.arm_value);
    TEST_ASSERT_EQUAL(8883, out.settings.mqtt.port);
    TEST_ASSERT_FALSE(out.domeFromNvs);
    TEST_ASSERT_FALSE(out.moveMqttPassword);
    TEST_ASSERT_FALSE(out.moveApiKey);
}

void test_migration_dome_from_nvs_when_json_has_none()
{
    V1Inputs in = v1();
    in.jsonHadDome = false;
    in.nvsDomeValid = true;
    in.nvsDome.driver_type = 1;
    in.nvsDome.hb_rpwm_pin = 14;
    in.nvsDome.move_timeout_ms = 45000;
    strcpy(in.nvsDome.unique_id, "0123456789ABCDEF0123456789ABCDEF");
    in.nvsDome.last_state = 1;
    V1Result out;
    migrateV1ToV2(in, out);
    TEST_ASSERT_TRUE(out.domeFromNvs);
    TEST_ASSERT_EQUAL(1, out.settings.dome.driver_type);
    TEST_ASSERT_EQUAL(14, out.settings.dome.hb_rpwm_pin);
    TEST_ASSERT_EQUAL(45000, out.settings.dome.move_timeout_ms);
    // identity is never carried by the migration
    TEST_ASSERT_EQUAL_STRING("", out.settings.dome.unique_id);
    TEST_ASSERT_EQUAL(4, out.settings.dome.last_state);
}

void test_migration_json_dome_wins_over_nvs()
{
    V1Inputs in = v1();
    in.jsonHadDome = true;
    in.fromJson.dome.driver_type = 2;
    in.nvsDomeValid = true;
    in.nvsDome.driver_type = 1;
    V1Result out;
    migrateV1ToV2(in, out);
    TEST_ASSERT_FALSE(out.domeFromNvs);
    TEST_ASSERT_EQUAL(2, out.settings.dome.driver_type);
}

void test_migration_no_nvs_dome_uses_defaults()
{
    V1Inputs in = v1();
    in.nvsDomeValid = false;
    V1Result out;
    migrateV1ToV2(in, out);
    TEST_ASSERT_FALSE(out.domeFromNvs);
    TEST_ASSERT_EQUAL(0, out.settings.dome.driver_type);
}

void test_migration_moves_secrets()
{
    V1Inputs in = v1();
    strcpy(in.jsonMqttPassword, "s3cret");
    strcpy(in.jsonApiKey, "mykey");
    V1Result out;
    migrateV1ToV2(in, out);
    TEST_ASSERT_TRUE(out.moveMqttPassword);
    TEST_ASSERT_EQUAL_STRING("s3cret", out.settings.mqtt.password);
    TEST_ASSERT_TRUE(out.moveApiKey);
    TEST_ASSERT_EQUAL_STRING("mykey", out.apiKey);
}

void test_migration_result_validates()
{
    V1Inputs in = v1();
    V1Result out;
    migrateV1ToV2(in, out);
    ValidationResult vr;
    validateSettings(out.settings, vr);
    TEST_ASSERT_TRUE_MESSAGE(vr.ok(), vr.summary().c_str());
}

void test_initial_ap_password()
{
    char pw[65];
    initialApPassword(false, pw, sizeof(pw));
    TEST_ASSERT_EQUAL_STRING("alpaca-setup", pw);
    initialApPassword(true, pw, sizeof(pw));
    TEST_ASSERT_EQUAL_STRING("", pw);
}

void test_const_time_equal()
{
    uint8_t a[32], b[32];
    memset(a, 7, 32); memset(b, 7, 32);
    TEST_ASSERT_TRUE(constTimeEqual(a, b, 32));
    b[31] = 8;
    TEST_ASSERT_FALSE(constTimeEqual(a, b, 32));
    b[31] = 7; b[0] = 0;
    TEST_ASSERT_FALSE(constTimeEqual(a, b, 32));
}

// ---- auth throttle -------------------------------------------------------------------
void test_throttle_locks_after_five_failures()
{
    AuthThrottle t;
    uint32_t now = 1000;
    for (int i = 0; i < 4; i++) { TEST_ASSERT_FALSE(t.recordFailure(now)); now += 1000; }
    TEST_ASSERT_FALSE(t.locked(now));
    TEST_ASSERT_TRUE(t.recordFailure(now));
    TEST_ASSERT_TRUE(t.locked(now));
    TEST_ASSERT_TRUE(t.locked(now + 29999));
    TEST_ASSERT_FALSE(t.locked(now + 30000));
    TEST_ASSERT_EQUAL(30000, (int)t.retryAfterMs(now));
}

void test_throttle_window_expires()
{
    AuthThrottle t;
    uint32_t now = 0;
    for (int i = 0; i < 4; i++) t.recordFailure(now);
    now += 61000;                                  // older failures fall out of the window
    TEST_ASSERT_FALSE(t.recordFailure(now));
    TEST_ASSERT_FALSE(t.locked(now));
}

void test_throttle_success_resets_and_wraparound()
{
    AuthThrottle t;
    uint32_t now = 100;
    for (int i = 0; i < 4; i++) t.recordFailure(now);
    t.recordSuccess();
    for (int i = 0; i < 4; i++) TEST_ASSERT_FALSE(t.recordFailure(now));
    TEST_ASSERT_FALSE(t.locked(now));

    AuthThrottle w;                                // millis() wrap
    uint32_t near = 0xFFFFFFFFu - 1000;
    for (int i = 0; i < 5; i++) w.recordFailure(near);
    TEST_ASSERT_TRUE(w.locked(near + 500));
    TEST_ASSERT_TRUE(w.locked(near + 20000));      // wrapped past 0
    TEST_ASSERT_FALSE(w.locked(near + 31000));
}


// ---- sanitizer ------------------------------------------------------------------------
static bool contains(const std::vector<std::string>& v, const char* n)
{
    for (const std::string& x : v) if (x == n) return true;
    return false;
}

void test_sanitize_valid_is_untouched()
{
    Settings s = defaults();
    std::vector<std::string> ch;
    TEST_ASSERT_EQUAL(0, (int)sanitizeSettings(s, ch));
    TEST_ASSERT_TRUE(ch.empty());
}

void test_sanitize_replaces_invalid_fields_with_defaults()
{
    Settings s = defaults();
    s.mqtt.publish_interval_ms = 1000;
    s.safety.sky_temp.weight = 7.0f;
    s.safety.trend_window_s = 5;
    s.hardware.measure_interval_ms = 100;
    std::vector<std::string> ch;
    TEST_ASSERT_EQUAL(4, (int)sanitizeSettings(s, ch));
    TEST_ASSERT_TRUE(contains(ch, "mqtt.publish_interval_ms"));
    TEST_ASSERT_TRUE(contains(ch, "safety.sky_temp.weight"));
    TEST_ASSERT_EQUAL(30000, (int)s.mqtt.publish_interval_ms);
    TEST_ASSERT_EQUAL_FLOAT(1.0f, s.safety.sky_temp.weight);
    TEST_ASSERT_TRUE(check(s).ok());
}

void test_sanitize_keeps_valid_neighbours()
{
    Settings s = defaults();
    s.safety.humidity.arm_value = 70.0f;       // valid, custom
    s.safety.humidity.weight = -1.0f;          // invalid
    s.mqtt.port = 8883;
    std::vector<std::string> ch;
    sanitizeSettings(s, ch);
    TEST_ASSERT_EQUAL_FLOAT(70.0f, s.safety.humidity.arm_value);
    TEST_ASSERT_EQUAL(8883, s.mqtt.port);
    TEST_ASSERT_EQUAL(1, (int)ch.size());
}

void test_sanitize_mqtt_enabled_without_broker_disables()
{
    Settings s = defaults();
    s.mqtt.enabled = true;
    std::vector<std::string> ch;
    sanitizeSettings(s, ch);
    TEST_ASSERT_FALSE(s.mqtt.enabled);
    TEST_ASSERT_TRUE(contains(ch, "mqtt.broker"));
}

void test_sanitize_dome_stale_dependency()
{
    Settings s = defaults();
    s.hardware.measure_interval_ms = 20000;     // stale_safety_ms (30000) < 2 x interval
    std::vector<std::string> ch;
    sanitizeSettings(s, ch);
    TEST_ASSERT_EQUAL(40000, (int)s.dome.stale_safety_ms);
    TEST_ASSERT_EQUAL(20000, (int)s.hardware.measure_interval_ms);   // interval kept
    TEST_ASSERT_TRUE(check(s).ok());
}

void test_sanitize_pin_conflict_and_nan()
{
    Settings s = defaults();
    s.hardware.wifi_led_pin = s.dome.beacon_pin;
    s.safety.temperature.arm_value = NAN;
    std::vector<std::string> ch;
    sanitizeSettings(s, ch);
    TEST_ASSERT_TRUE(check(s).ok());
    TEST_ASSERT_TRUE(contains(ch, "safety.temperature.arm"));
    TEST_ASSERT_TRUE(isfinite(s.safety.temperature.arm_value));
}

void test_sanitize_never_touches_identity_or_secrets()
{
    Settings s = defaults();
    strcpy(s.dome.unique_id, "0123456789ABCDEF0123456789ABCDEF");
    s.dome.last_state = 2;
    strcpy(s.mqtt.password, "pw");
    s.dome.move_timeout_ms = 1;
    s.mqtt.publish_interval_ms = 1;
    std::vector<std::string> ch;
    sanitizeSettings(s, ch);
    TEST_ASSERT_EQUAL_STRING("0123456789ABCDEF0123456789ABCDEF", s.dome.unique_id);
    TEST_ASSERT_EQUAL(2, s.dome.last_state);
    TEST_ASSERT_EQUAL_STRING("pw", s.mqtt.password);
    TEST_ASSERT_TRUE(check(s).ok());
}

void test_sanitize_everything_broken_ends_valid()
{
    Settings s;
    memset(&s, 0xFF, sizeof(s));               // garbage in every field
    s.hardware.hostname[sizeof(s.hardware.hostname) - 1] = ' ';
    s.mqtt.broker[sizeof(s.mqtt.broker) - 1] = ' ';
    s.mqtt.username[sizeof(s.mqtt.username) - 1] = ' ';
    s.mqtt.topic_prefix[sizeof(s.mqtt.topic_prefix) - 1] = ' ';
    std::vector<std::string> ch;
    TEST_ASSERT_TRUE(sanitizeSettings(s, ch) > 0);
    ValidationResult vr = check(s);
    TEST_ASSERT_TRUE_MESSAGE(vr.ok(), vr.summary().c_str());
}

void test_ntp_server_rules()
{
    Settings s = defaults();
    TEST_ASSERT_EQUAL_STRING("pool.ntp.org", s.hardware.ntp_server);
    TEST_ASSERT_FALSE(check(s).has("hardware.ntp_server"));
    s.hardware.ntp_server[0] = ' ';                       // empty = NTP disabled
    TEST_ASSERT_FALSE(check(s).has("hardware.ntp_server"));
    strcpy(s.hardware.ntp_server, "time-a.example.org");
    TEST_ASSERT_FALSE(check(s).has("hardware.ntp_server"));
    strcpy(s.hardware.ntp_server, "bad server!");
    TEST_ASSERT_TRUE(check(s).has("hardware.ntp_server"));
    memset(s.hardware.ntp_server, 'a', sizeof(s.hardware.ntp_server));   // not terminated
    TEST_ASSERT_TRUE(check(s).has("hardware.ntp_server"));
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_ntp_server_rules);
    RUN_TEST(test_defaults_are_valid);
    RUN_TEST(test_weight_out_of_range);
    RUN_TEST(test_non_finite_values);
    RUN_TEST(test_delays_and_trend_window);
    RUN_TEST(test_trend_thresholds_positive);
    RUN_TEST(test_stale_limits);
    RUN_TEST(test_mqtt_rules);
    RUN_TEST(test_hardware_rules);
    RUN_TEST(test_ap_password_rules);
    RUN_TEST(test_api_key_rules);
    RUN_TEST(test_dome_pin_rules_kept);
    RUN_TEST(test_dome_timing_rules_kept);
    RUN_TEST(test_pin_conflicts_across_sections);
    RUN_TEST(test_multiple_errors_collected);
    RUN_TEST(test_migration_keeps_json_values);
    RUN_TEST(test_migration_dome_from_nvs_when_json_has_none);
    RUN_TEST(test_migration_json_dome_wins_over_nvs);
    RUN_TEST(test_migration_no_nvs_dome_uses_defaults);
    RUN_TEST(test_migration_moves_secrets);
    RUN_TEST(test_migration_result_validates);
    RUN_TEST(test_initial_ap_password);
    RUN_TEST(test_const_time_equal);
    RUN_TEST(test_throttle_locks_after_five_failures);
    RUN_TEST(test_throttle_window_expires);
    RUN_TEST(test_throttle_success_resets_and_wraparound);
    RUN_TEST(test_sanitize_valid_is_untouched);
    RUN_TEST(test_sanitize_replaces_invalid_fields_with_defaults);
    RUN_TEST(test_sanitize_keeps_valid_neighbours);
    RUN_TEST(test_sanitize_mqtt_enabled_without_broker_disables);
    RUN_TEST(test_sanitize_dome_stale_dependency);
    RUN_TEST(test_sanitize_pin_conflict_and_nan);
    RUN_TEST(test_sanitize_never_touches_identity_or_secrets);
    RUN_TEST(test_sanitize_everything_broken_ends_valid);
    return UNITY_END();
}
