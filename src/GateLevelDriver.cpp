#include "GateLevelDriver.h"

bool GateLevelDriver::begin()
{
    if (_pin < 0) {
        _fault = DriverFault::Unconfigured;
        return false;
    }
    digitalWrite(_pin, _offLevel());   // OFF level latched before the pin becomes an output
    pinMode(_pin, OUTPUT);
    digitalWrite(_pin, _offLevel());
    return true;
}

void GateLevelDriver::drive(DriveCmd cmd, uint32_t)
{
    if (_pin < 0) return;
    if (cmd == DriveCmd::Open)       digitalWrite(_pin, _onLevel());
    else if (cmd == DriveCmd::Close) digitalWrite(_pin, _offLevel());
    // Stop: no physical change possible
}
