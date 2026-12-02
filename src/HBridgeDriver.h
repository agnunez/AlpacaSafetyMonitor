#pragma once
#include <Arduino.h>
#include "IRoofDriver.h"

struct HBridgeConfig {
    int8_t   rpwm_pin = -1;      // open direction
    int8_t   lpwm_pin = -1;      // close direction
    int8_t   en_pin = -1;        // R_EN + L_EN tied
    int8_t   is_r_pin = -1;      // current sense (ADC1), -1 disables
    int8_t   is_l_pin = -1;
    uint32_t pwm_freq = 20000;
    uint32_t ramp_ms = 1500;
    uint8_t  max_duty_pct = 100;
    uint16_t overcurrent_raw = 2500;   // 0 disables the overcurrent check
    uint32_t blanking_ms = 300;
};

// BTS7960 / IBT-2 DC motor driver on two LEDC channels (10-bit).
class HBridgeDriver : public IRoofDriver {
public:
    explicit HBridgeDriver(const HBridgeConfig& cfg) : _c(cfg) {}

    bool begin() override;
    void drive(DriveCmd cmd, uint32_t now) override;
    void emergencyStop() override;
    void update(uint32_t now) override;
    bool canStopMidTravel() const override { return true; }
    bool canRetryAfterTimeout() const override { return true; }
    DriverFault fault() const override { return _fault; }
    void clearFault() override;
    const char* name() const override { return "hbridge"; }

private:
    static constexpr uint8_t  CH_R = 0;
    static constexpr uint8_t  CH_L = 1;
    static constexpr uint8_t  RES_BITS = 10;
    static constexpr uint32_t DUTY_MAX = (1u << RES_BITS) - 1;
    static constexpr uint8_t  MEDIAN_N = 5;

    HBridgeConfig _c;
    bool        _ready = false;
    DriveCmd    _dir = DriveCmd::Stop;
    DriverFault _fault = DriverFault::None;
    uint32_t    _startMs = 0;
    uint32_t    _targetDuty = 0;
    uint32_t    _lastSenseMs = 0;
    bool        _senseArmed = false;
    uint16_t    _ring[MEDIAN_N] = {0};
    uint8_t     _ringCount = 0;
    uint8_t     _ringPos = 0;
    uint8_t     _satCount = 0;

    void _outputsOff();
    void _writeDuty(uint32_t duty);
    void _sense(uint32_t now);
};
