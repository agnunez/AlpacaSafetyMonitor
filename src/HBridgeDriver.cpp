#include "HBridgeDriver.h"

bool HBridgeDriver::begin()
{
    if (_c.rpwm_pin < 0 || _c.lpwm_pin < 0 || _c.en_pin < 0) {
        _fault = DriverFault::Unconfigured;
        return false;
    }
    // Pre-load LOW levels BEFORE switching the pins to OUTPUT so nothing glitches
    // (EN also has an external pull-down).
    digitalWrite(_c.en_pin, LOW);
    digitalWrite(_c.rpwm_pin, LOW);
    digitalWrite(_c.lpwm_pin, LOW);
    pinMode(_c.en_pin, OUTPUT);
    digitalWrite(_c.en_pin, LOW);

    ledcSetup(CH_R, _c.pwm_freq, RES_BITS);
    ledcSetup(CH_L, _c.pwm_freq, RES_BITS);
    ledcWrite(CH_R, 0);
    ledcWrite(CH_L, 0);
    ledcAttachPin(_c.rpwm_pin, CH_R);
    ledcAttachPin(_c.lpwm_pin, CH_L);
    ledcWrite(CH_R, 0);
    ledcWrite(CH_L, 0);

    uint8_t pct = _c.max_duty_pct;
    if (pct < 1) pct = 1;
    if (pct > 100) pct = 100;
    _targetDuty = (DUTY_MAX * pct) / 100;

    _ready = true;
    return true;
}

void HBridgeDriver::_outputsOff()
{
    if (!_ready) return;
    ledcWrite(CH_R, 0);
    ledcWrite(CH_L, 0);
    digitalWrite(_c.en_pin, LOW);
}

void HBridgeDriver::_writeDuty(uint32_t duty)
{
    if (_dir == DriveCmd::Open) {
        ledcWrite(CH_L, 0);
        ledcWrite(CH_R, duty);
    } else if (_dir == DriveCmd::Close) {
        ledcWrite(CH_R, 0);
        ledcWrite(CH_L, duty);
    }
}

void HBridgeDriver::drive(DriveCmd cmd, uint32_t now)
{
    if (!_ready) return;
    if (cmd == DriveCmd::Stop || _fault != DriverFault::None) {
        _dir = DriveCmd::Stop;
        _outputsOff();
        _senseArmed = false;
        return;
    }
    if (cmd == _dir) return;

    // New direction: drop everything first, then start from zero duty
    ledcWrite(CH_R, 0);
    ledcWrite(CH_L, 0);
    _dir = cmd;
    _startMs = now;
    _ringCount = 0;
    _ringPos = 0;
    _satCount = 0;
    _lastSenseMs = now;
    _senseArmed = true;
    digitalWrite(_c.en_pin, HIGH);
    _writeDuty(0);
}

void HBridgeDriver::emergencyStop()
{
    _dir = DriveCmd::Stop;
    _senseArmed = false;
    _outputsOff();
}

void HBridgeDriver::clearFault()
{
    if (_fault == DriverFault::Unconfigured) return;
    _fault = DriverFault::None;
}

static uint16_t median5(const uint16_t* v)
{
    uint16_t a[5];
    for (int i = 0; i < 5; i++) a[i] = v[i];
    for (int i = 1; i < 5; i++) {
        uint16_t k = a[i];
        int j = i - 1;
        while (j >= 0 && a[j] > k) { a[j + 1] = a[j]; j--; }
        a[j + 1] = k;
    }
    return a[2];
}

void HBridgeDriver::_sense(uint32_t now)
{
    if (_c.is_r_pin < 0 && _c.is_l_pin < 0) return;
    if ((uint32_t)(now - _lastSenseMs) < 10) return;
    _lastSenseMs = now;

    uint16_t r = (_c.is_r_pin >= 0) ? analogRead(_c.is_r_pin) : 0;
    uint16_t l = (_c.is_l_pin >= 0) ? analogRead(_c.is_l_pin) : 0;
    uint16_t m = (r > l) ? r : l;

    _ring[_ringPos] = m;
    _ringPos = (_ringPos + 1) % MEDIAN_N;
    if (_ringCount < MEDIAN_N) _ringCount++;

    // Blanking window after motion start (inrush)
    if ((uint32_t)(now - _startMs) < _c.blanking_ms) {
        _satCount = 0;
        return;
    }

    if (r >= 4000 || l >= 4000) {
        if (++_satCount >= 3) {
            emergencyStop();
            _fault = DriverFault::SenseSaturated;
            return;
        }
    } else {
        _satCount = 0;
    }

    if (_c.overcurrent_raw > 0 && _ringCount >= MEDIAN_N && median5(_ring) > _c.overcurrent_raw) {
        emergencyStop();
        _fault = DriverFault::Overcurrent;
    }
}

void HBridgeDriver::update(uint32_t now)
{
    if (!_ready || _dir == DriveCmd::Stop) return;

    // Linear duty ramp
    uint32_t el = (uint32_t)(now - _startMs);
    uint32_t duty = _targetDuty;
    if (_c.ramp_ms > 0 && el < _c.ramp_ms) {
        duty = (uint32_t)(((uint64_t)_targetDuty * el) / _c.ramp_ms);
    }
    _writeDuty(duty);

    if (_senseArmed) _sense(now);
}
