#include "PinValidation.h"

static const int8_t OUT_PINS[] = {4, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27, 32, 33};
static const int8_t IN_ONLY_PINS[] = {34, 35, 36, 39};
static const int8_t ADC1_PINS[] = {32, 33, 34, 35, 36, 39};

static bool inList(const int8_t* list, size_t n, int pin)
{
    for (size_t i = 0; i < n; i++) if (list[i] == pin) return true;
    return false;
}

bool pinAllowedOutput(int pin)
{
    if (pin < 0) return true;
    return inList(OUT_PINS, sizeof(OUT_PINS), pin);
}

bool pinAllowedInput(int pin)
{
    if (pin < 0) return true;
    return inList(OUT_PINS, sizeof(OUT_PINS), pin) || inList(IN_ONLY_PINS, sizeof(IN_ONLY_PINS), pin);
}

bool pinAllowedAdc1(int pin)
{
    if (pin < 0) return true;
    return inList(ADC1_PINS, sizeof(ADC1_PINS), pin);
}

namespace {
struct PinUse {
    int pin;
    const char* name;
};

bool fail(char* err, size_t n, const char* fmt, const char* a, const char* b = "")
{
    snprintf(err, n, fmt, a, b);
    return false;
}

bool inRange(uint32_t v, uint32_t lo, uint32_t hi) { return v >= lo && v <= hi; }
}

bool validateDomeConfig(const DomeConfig& dm, const HardwareConfig& hw, char* err, size_t errSize)
{
    if (dm.driver_type > 2) return fail(err, errSize, "%s", "invalid driver_type");

    PinUse uses[20];
    size_t n = 0;
    auto addOut = [&](int pin, const char* name) -> bool {
        if (pin < 0) return true;
        if (!pinAllowedOutput(pin)) { snprintf(err, errSize, "%s: GPIO%d cannot be used as output", name, pin); return false; }
        uses[n++] = {pin, name};
        return true;
    };
    auto addIn = [&](int pin, const char* name) -> bool {
        if (pin < 0) return true;
        if (!pinAllowedInput(pin)) { snprintf(err, errSize, "%s: GPIO%d cannot be used as input", name, pin); return false; }
        uses[n++] = {pin, name};
        return true;
    };
    auto addAdc = [&](int pin, const char* name) -> bool {
        if (pin < 0) return true;
        if (!pinAllowedAdc1(pin)) { snprintf(err, errSize, "%s: GPIO%d is not an ADC1 pin", name, pin); return false; }
        uses[n++] = {pin, name};
        return true;
    };

    if (dm.driver_type == 1) {
        if (dm.hb_rpwm_pin < 0 || dm.hb_lpwm_pin < 0 || dm.hb_en_pin < 0)
            return fail(err, errSize, "%s", "H-bridge needs RPWM, LPWM and EN pins");
        if (!addOut(dm.hb_rpwm_pin, "hb_rpwm_pin")) return false;
        if (!addOut(dm.hb_lpwm_pin, "hb_lpwm_pin")) return false;
        if (!addOut(dm.hb_en_pin, "hb_en_pin")) return false;
        if (!addAdc(dm.hb_is_r_pin, "hb_is_r_pin")) return false;
        if (!addAdc(dm.hb_is_l_pin, "hb_is_l_pin")) return false;
    } else if (dm.driver_type == 2) {
        if (dm.gate_pin < 0) return fail(err, errSize, "%s", "gate driver needs gate_pin");
        if (!addOut(dm.gate_pin, "gate_pin")) return false;
    }
    if (dm.driver_type != 0) {
        if (dm.endstop_open_pin < 0 || dm.endstop_close_pin < 0)
            return fail(err, errSize, "%s", "both endstop pins are required");
    }
    if (!addIn(dm.endstop_open_pin, "endstop_open_pin")) return false;
    if (!addIn(dm.endstop_close_pin, "endstop_close_pin")) return false;
    if (!addIn(dm.button_open_pin, "button_open_pin")) return false;
    if (!addIn(dm.button_close_pin, "button_close_pin")) return false;
    if (!addIn(dm.button_stop_pin, "button_stop_pin")) return false;
    if (!addOut(dm.beacon_pin, "beacon_pin")) return false;

    // Non-roof pins participate in the duplicate check only
    if (hw.i2c_sda >= 0) uses[n++] = {hw.i2c_sda, "i2c_sda"};
    if (hw.i2c_scl >= 0) uses[n++] = {hw.i2c_scl, "i2c_scl"};
    if (hw.wifi_led_pin >= 0) uses[n++] = {hw.wifi_led_pin, "wifi_led_pin"};

    for (size_t i = 0; i < n; i++)
        for (size_t j = i + 1; j < n; j++)
            if (uses[i].pin == uses[j].pin) {
                snprintf(err, errSize, "GPIO%d used twice (%s and %s)", uses[i].pin, uses[i].name, uses[j].name);
                return false;
            }

    // Timing bounds
    if (!inRange(dm.move_timeout_ms, 5000, 600000)) return fail(err, errSize, "%s", "move_timeout_ms must be 5000..600000");
    if (!inRange(dm.reversal_ms, 100, 30000))       return fail(err, errSize, "%s", "reversal_ms must be 100..30000");
    if (!inRange(dm.debounce_ms, 5, 500))           return fail(err, errSize, "%s", "debounce_ms must be 5..500");
    if (!inRange(dm.retry_pause_ms, 100, 30000))    return fail(err, errSize, "%s", "retry_pause_ms must be 100..30000");
    if (!inRange(dm.prewarn_ms, 0, 30000))          return fail(err, errSize, "%s", "prewarn_ms must be 0..30000");
    if (!inRange(dm.min_travel_ms, 0, 300000))      return fail(err, errSize, "%s", "min_travel_ms must be 0..300000");
    if (dm.min_travel_ms >= dm.move_timeout_ms)     return fail(err, errSize, "%s", "min_travel_ms must be below move_timeout_ms");
    if (!inRange(dm.endstop_release_ms, 500, 300000)) return fail(err, errSize, "%s", "endstop_release_ms must be 500..300000");
    if (!inRange(dm.override_expiry_s, 60, 86400))  return fail(err, errSize, "%s", "override_expiry_s must be 60..86400");
    if (!inRange(dm.stale_safety_ms, 5000, 600000)) return fail(err, errSize, "%s", "stale_safety_ms must be 5000..600000");
    if (dm.stale_safety_ms < 2UL * hw.measure_interval_ms)
        return fail(err, errSize, "%s", "stale_safety_ms must be at least 2x measure_interval_ms");
    if (!inRange(dm.boot_grace_ms, 0, 600000))      return fail(err, errSize, "%s", "boot_grace_ms must be 0..600000");
    if (!inRange(dm.supervisor_backoff_ms, 1000, 3600000)) return fail(err, errSize, "%s", "supervisor_backoff_ms must be 1000..3600000");
    if (!inRange(dm.supervisor_max_attempts, 1, 10)) return fail(err, errSize, "%s", "supervisor_max_attempts must be 1..10");

    // H-bridge parameters
    if (!inRange(dm.hb_max_duty_pct, 10, 100))      return fail(err, errSize, "%s", "hb_max_duty_pct must be 10..100");
    if (!inRange(dm.hb_pwm_freq, 1000, 40000))      return fail(err, errSize, "%s", "hb_pwm_freq must be 1000..40000");
    if (!inRange(dm.hb_ramp_ms, 0, 10000))          return fail(err, errSize, "%s", "hb_ramp_ms must be 0..10000");
    if (dm.hb_overcurrent_raw != 0 && !inRange(dm.hb_overcurrent_raw, 100, 4095))
        return fail(err, errSize, "%s", "hb_overcurrent_raw must be 0 or 100..4095");
    if (!inRange(dm.hb_blanking_ms, 0, 5000))       return fail(err, errSize, "%s", "hb_blanking_ms must be 0..5000");
    return true;
}
