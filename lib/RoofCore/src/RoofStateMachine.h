#pragma once
// Pure roof/shutter state machine. No Arduino dependency; time is passed in as `now`
// (a free-running, wrapping uint32_t millisecond counter).
//
// Commands (open/close/abort/clearError) only validate and set pending state; the
// pending state is consumed in update(). This makes the class safe to drive from a
// command queue / dedicated task later.
#include <stdint.h>
#include <functional>
#include "RoofTypes.h"
#include "IRoofDriver.h"
#include "IRoofIO.h"

class RoofStateMachine {
public:
    using StateChangeCallback = std::function<void(ShutterStatus, const char* reason)>;

    RoofStateMachine(IRoofDriver& driver, IRoofIO& io, const RoofParams& params);

    // Reads inputs, derives the boot state (no motion).
    void begin(uint32_t now);
    void update(uint32_t now);

    // --- commands (set pending state only) ---
    DomeCommandResult open(uint32_t now);
    DomeCommandResult close(uint32_t now);
    DomeCommandResult abort();
    DomeCommandResult clearError();

    // --- safety override (RAM only) ---
    void setOverride(bool on, uint32_t now);
    bool overrideActive(uint32_t now) const;

    // --- configuration / wiring ---
    void setParams(const RoofParams& p) { _p = p; }
    const RoofParams& params() const { return _p; }
    void setIsSafe(std::function<bool()> f) { _isSafe = f; }
    void setOnChange(StateChangeCallback cb) { _onChange = cb; }
    void setOnPersist(std::function<void(ShutterStatus)> cb) { _onPersist = cb; }
    void setBootHint(uint8_t hint) { _bootHint = hint; }   // logging only
    // Alarm indication: beacon blinks while idle (moving always keeps it on)
    void setAlarmBeacon(bool on) { _alarmBeacon = on; }

    // --- accessors ---
    ShutterStatus status() const { return _status; }
    bool endstopOpen() const { return _eo.stable; }
    bool endstopClosed() const { return _ec.stable; }
    bool stopHeld() const { return _stop.stable; }
    bool isMoving() const { return _status == ShutterStatus::Opening || _status == ShutterStatus::Closing; }
    bool beaconOn() const { return _beacon; }
    ErrorCause errorCause() const { return _cause; }   // None unless status() == Error
    const char* lastReason() const { return _reason; }
    uint8_t bootHint() const { return _bootHint; }

private:
    struct Debounce {
        bool init = false, stable = false, last = false;
        uint32_t edgeMs = 0;
        // returns true on a rising edge of the stable value
        bool update(bool raw, uint32_t now, uint32_t ms);
    };
    enum class Phase : uint8_t { Idle, PreWarn, Reversal, Driving, RetryPause };

    IRoofDriver& _drv;
    IRoofIO&     _io;
    RoofParams   _p;
    std::function<bool()> _isSafe;
    StateChangeCallback _onChange;
    std::function<void(ShutterStatus)> _onPersist;

    ShutterStatus _status = ShutterStatus::Error;
    const char*   _reason = "init";
    uint8_t       _bootHint = 0;
    bool          _begun = false;

    Debounce _eo, _ec, _bo, _bc, _stop;

    Phase    _phase = Phase::Idle;
    DriveCmd _target = DriveCmd::Stop;
    uint32_t _phaseStartMs = 0;      // PreWarn start / RetryPause start
    uint32_t _motorStartMs = 0;
    bool     _motorOn = false;
    bool     _startSideActive = false;   // start-side endstop was active when the motor started
    bool     _retryDone = false;

    // last driven direction (kept across retry pause) for reversal dead time
    bool     _lastDirValid = false;
    DriveCmd _lastDir = DriveCmd::Stop;
    uint32_t _lastStopMs = 0;

    bool     _beacon = false;
    bool     _beaconInit = false;
    bool     _alarmBeacon = false;
    ErrorCause _cause = ErrorCause::Unconfigured;

    bool     _overrideOn = false;
    uint32_t _overrideSinceMs = 0;

    bool     _faultHandled = false;
    bool     _stopLatched = false;

    // pending state
    DriveCmd _pendingCmd = DriveCmd::Stop;
    bool     _pendingAbort = false;
    bool     _pendingClear = false;

    // helpers
    void setStatus(ShutterStatus s, const char* reason);
    void enterError(const char* reason, uint32_t now, ErrorCause cause);
    void stopMotor(uint32_t now);
    void startDriving(uint32_t now);
    void finishMove(ShutterStatus s, const char* reason, uint32_t now);
    bool reversalWaiting(uint32_t now) const;
    void deriveFromEndstops(uint32_t now);
    void acceptMove(DriveCmd cmd, uint32_t now);
    void consumePending(uint32_t now);
    void runPhase(uint32_t now);
    void setBeacon(bool on);
    bool overrideActiveInternal(uint32_t now) const;
    DomeCommandResult checkCommon(bool isOpen, uint32_t now);
};
