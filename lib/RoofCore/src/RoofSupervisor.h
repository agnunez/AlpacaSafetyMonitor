#pragma once
// Pure roof supervisor (C++14, no Arduino). Executed once per tick inside the roof task.
//
// Inputs: safety verdict snapshot (+ age), shutter status/error cause, override, driver fault.
// Outputs: effective safety, "request close", alarm state (+ raise/clear edges).
// All times are free-running wrapping uint32_t milliseconds.
#include <stdint.h>
#include "RoofTypes.h"

enum class SafetyIn : uint8_t { Unknown, Safe, Unsafe };      // mirror of SafetyVerdict
enum class EffSafety : uint8_t { Unknown, Safe, Unsafe };

struct SupervisorInput {
    uint32_t      now = 0;
    SafetyIn      verdict = SafetyIn::Unknown;
    uint32_t      verdictUpdatedMs = 0;
    ShutterStatus status = ShutterStatus::Error;
    ErrorCause    cause = ErrorCause::None;
    DriverFault   fault = DriverFault::None;
    bool          overrideActive = false;
};

struct SupervisorOutput {
    EffSafety eff = EffSafety::Unknown;
    uint32_t  safetyAgeMs = 0;
    bool      requestClose = false;
    bool      alarm = false;
    bool      alarmRaised = false;    // edge, true for one evaluate() only
    bool      alarmCleared = false;   // edge
};

class RoofSupervisor {
public:
    void setParams(const RoofParams& p) { _p = p; }
    void begin(uint32_t bootMs);
    SupervisorOutput evaluate(const SupervisorInput& in);

    // A manual Close / ClearError was accepted: forget alarm and attempt counters
    void manualRecovery();

    bool alarm() const { return _alarm; }
    const char* alarmReason() const { return _alarmReason; }   // "ALARM: ..." (valid while alarm)
    uint32_t attempts() const { return _attempts; }

    static const char* effName(EffSafety e);

private:
    RoofParams _p;
    uint32_t   _bootMs = 0;
    bool       _seenValid = false;

    uint32_t   _attempts = 0;
    bool       _errValid = false;
    uint32_t   _errSinceMs = 0;

    bool       _alarm = false;
    bool       _clearedPending = false;
    char       _alarmReason[48] = "";

    void resetState(SupervisorOutput& o);
    void raiseAlarm(const char* text, SupervisorOutput& o);
    void handleError(const SupervisorInput& in, SupervisorOutput& o);
};
