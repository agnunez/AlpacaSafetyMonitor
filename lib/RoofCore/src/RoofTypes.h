#pragma once
// Pure C++14 types shared by the roof state machine, drivers and the Arduino wrapper.
#include <stdint.h>

// ASCOM IDome ShutterStatus enum (https://ascom-standards.org/api/)
enum class ShutterStatus : uint8_t {
    Open    = 0,
    Closed  = 1,
    Opening = 2,
    Closing = 3,
    Error   = 4
};

enum class DriveCmd : uint8_t { Stop, Open, Close };

enum class DriverFault : uint8_t {
    None,
    Overcurrent,
    SenseSaturated,
    Unconfigured
};

enum class DriverType : uint8_t {
    None      = 0,
    HBridge   = 1,   // BTS7960 / IBT-2 DC motor driver
    GateLevel = 2    // garage/gate kit with one level input (ON = open, OFF = close)
};

enum class DomeCommandResult : uint8_t {
    Accepted,                 // command honored (pending, applied by update())
    NoOp,                     // already in target state / direction
    BlockedBySafety,          // open rejected: IsSafe=false and override not active
    HardwareNotConfigured,    // driver type None / pin missing
    Busy,                     // command not possible right now (e.g. clearError while moving)
    NotSupported,             // driver cannot do this (e.g. abort on gate kit)
    Faulted                   // refused: driver fault, both endstops active or STOP held
};

// Why the state machine is in ShutterStatus::Error (consumed by RoofSupervisor)
enum class ErrorCause : uint8_t {
    None,
    Timeout,        // move timeout (after the state machine's own retry)
    DriverFault,    // driver reported a fault (see DriverFault)
    BothEndstops,
    Plausibility,   // endstop plausibility (too fast / not released / opposite endstop at rest)
    StopPressed,
    Unknown,        // position unknown (boot, neither endstop active)
    Aborted,
    Unconfigured
};

// Plain copy of all timing / behaviour parameters (no references into settings).
struct RoofParams {
    DriverType driver_type      = DriverType::None;
    uint32_t move_timeout_ms    = 60000;
    uint32_t reversal_ms        = 1500;
    uint32_t debounce_ms        = 40;
    uint32_t retry_pause_ms     = 1500;
    uint32_t prewarn_ms         = 3000;
    uint32_t min_travel_ms      = 5000;
    uint32_t endstop_release_ms = 5000;
    uint32_t override_expiry_ms = 1800000;
    // Supervisor (see RoofSupervisor)
    uint32_t stale_safety_ms        = 30000;
    uint32_t boot_grace_ms          = 90000;
    uint32_t supervisor_backoff_ms  = 60000;
    uint32_t supervisor_max_attempts = 3;
    bool     button_open_enabled  = false;
    bool     button_close_enabled = false;
    bool     button_stop_enabled  = false;
};

// Single name table for the ASCOM ShutterStatus values (REST, MQTT, Alpaca setup page, logs)
inline const char* shutterStatusName(ShutterStatus s)
{
    switch (s) {
        case ShutterStatus::Open:    return "Open";
        case ShutterStatus::Closed:  return "Closed";
        case ShutterStatus::Opening: return "Opening";
        case ShutterStatus::Closing: return "Closing";
        case ShutterStatus::Error:   return "Error";
    }
    return "Unknown";
}

// Machine readable result of a roof command (REST JSON "result")
inline const char* domeCommandResultName(DomeCommandResult r)
{
    switch (r) {
        case DomeCommandResult::Accepted:              return "accepted";
        case DomeCommandResult::NoOp:                  return "noop";
        case DomeCommandResult::BlockedBySafety:       return "blocked_by_safety";
        case DomeCommandResult::HardwareNotConfigured: return "hardware_not_configured";
        case DomeCommandResult::Busy:                  return "busy";
        case DomeCommandResult::NotSupported:          return "not_supported";
        case DomeCommandResult::Faulted:               return "faulted";
    }
    return "unknown";
}

// Human readable refusal text; nullptr when the command was accepted / was a no-op
inline const char* domeCommandResultMessage(DomeCommandResult r)
{
    switch (r) {
        case DomeCommandResult::BlockedBySafety:       return "Unsafe conditions; opening blocked";
        case DomeCommandResult::HardwareNotConfigured: return "Dome hardware not configured";
        case DomeCommandResult::Faulted:               return "Roof fault, both endstops active or STOP pressed";
        case DomeCommandResult::Busy:                  return "Roof busy";
        case DomeCommandResult::NotSupported:          return "gate driver cannot stop mid-travel";
        default:                                       return nullptr;
    }
}
