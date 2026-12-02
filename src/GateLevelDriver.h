#pragma once
#include <Arduino.h>
#include "IRoofDriver.h"

// Commercial gate/garage kit with ONE level input: ON = open, OFF = close.
// It cannot stop mid-travel; Stop / emergencyStop leave the output unchanged.
// OFF at boot means the kit closes (accepted fail-safe).
class GateLevelDriver : public IRoofDriver {
public:
    GateLevelDriver(int8_t pin, bool activeLow) : _pin(pin), _activeLow(activeLow) {}

    bool begin() override;
    void drive(DriveCmd cmd, uint32_t now) override;
    void emergencyStop() override {}
    void update(uint32_t) override {}
    bool canStopMidTravel() const override { return false; }
    bool canRetryAfterTimeout() const override { return false; }
    DriverFault fault() const override { return _fault; }
    void clearFault() override {}
    const char* name() const override { return "gate"; }

private:
    int8_t _pin;
    bool   _activeLow;
    DriverFault _fault = DriverFault::None;
    uint8_t _onLevel() const { return _activeLow ? LOW : HIGH; }
    uint8_t _offLevel() const { return _activeLow ? HIGH : LOW; }
};
