#pragma once
#include <stdint.h>
#include "RoofTypes.h"

class IRoofDriver {
public:
    virtual ~IRoofDriver() {}
    virtual bool begin() = 0;
    virtual void drive(DriveCmd cmd, uint32_t now) = 0;
    virtual void emergencyStop() = 0;
    virtual void update(uint32_t now) = 0;
    virtual bool canStopMidTravel() const = 0;
    virtual bool canRetryAfterTimeout() const = 0;
    virtual DriverFault fault() const = 0;
    virtual void clearFault() = 0;
    virtual const char* name() const = 0;
};
