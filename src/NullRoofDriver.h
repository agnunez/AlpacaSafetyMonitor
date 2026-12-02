#pragma once
#include "IRoofDriver.h"

// Used for DriverType::None -- touches no pins.
class NullRoofDriver : public IRoofDriver {
public:
    bool begin() override { return false; }
    void drive(DriveCmd, uint32_t) override {}
    void emergencyStop() override {}
    void update(uint32_t) override {}
    bool canStopMidTravel() const override { return false; }
    bool canRetryAfterTimeout() const override { return false; }
    DriverFault fault() const override { return DriverFault::Unconfigured; }
    void clearFault() override {}
    const char* name() const override { return "none"; }
};
