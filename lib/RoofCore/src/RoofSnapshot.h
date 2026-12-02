#pragma once
// Plain-data status snapshot published by the roof task every tick, plus the command
// vocabulary of the command queue and a pure pre-check that gives HTTP/Alpaca handlers an
// immediate DomeCommandResult without touching the state machine.
#include <stdint.h>
#include "RoofTypes.h"
#include "RoofSupervisor.h"

enum class RoofCmdType : uint8_t { Open, Close, Abort, ClearError, SetOverride };

struct RoofCmd {
    RoofCmdType type;
    bool        arg;      // SetOverride: on/off
};

struct RoofSnapshot {
    bool          valid = false;
    DriverType    driverType = DriverType::None;
    ShutterStatus status = ShutterStatus::Error;
    bool          endstopOpen = false;
    bool          endstopClosed = false;
    bool          moving = false;
    bool          stopHeld = false;       // STOP button enabled and asserted
    bool          overrideActive = false;
    bool          canStop = false;        // driver can stop mid travel
    DriverFault   fault = DriverFault::None;
    ErrorCause    cause = ErrorCause::None;
    EffSafety     eff = EffSafety::Unknown;
    uint32_t      safetyAgeMs = 0;
    bool          alarm = false;
    char          reason[48] = "";
    char          alarmReason[48] = "";
};

namespace RoofPrecheck {

inline DomeCommandResult common(const RoofSnapshot& s)
{
    if (s.driverType == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (s.stopHeld) return DomeCommandResult::Faulted;
    if (s.endstopOpen && s.endstopClosed) return DomeCommandResult::Faulted;
    return DomeCommandResult::Accepted;
}

inline DomeCommandResult open(const RoofSnapshot& s)
{
    DomeCommandResult r = common(s);
    if (r != DomeCommandResult::Accepted) return r;
    if (s.eff != EffSafety::Safe && !s.overrideActive) return DomeCommandResult::BlockedBySafety;
    if (s.status == ShutterStatus::Open || s.status == ShutterStatus::Opening) return DomeCommandResult::NoOp;
    return DomeCommandResult::Accepted;
}

inline DomeCommandResult close(const RoofSnapshot& s)
{
    DomeCommandResult r = common(s);
    if (r != DomeCommandResult::Accepted) return r;
    if (s.status == ShutterStatus::Closed || s.status == ShutterStatus::Closing) return DomeCommandResult::NoOp;
    return DomeCommandResult::Accepted;
}

inline DomeCommandResult abort(const RoofSnapshot& s)
{
    if (s.driverType == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (!s.canStop) return DomeCommandResult::NotSupported;
    if (!s.moving) return DomeCommandResult::NoOp;
    return DomeCommandResult::Accepted;
}

inline DomeCommandResult clearError(const RoofSnapshot& s)
{
    if (s.driverType == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (s.moving) return DomeCommandResult::Busy;
    if (s.stopHeld) return DomeCommandResult::Faulted;
    if (s.status != ShutterStatus::Error) return DomeCommandResult::NoOp;
    return DomeCommandResult::Accepted;
}

} // namespace RoofPrecheck
