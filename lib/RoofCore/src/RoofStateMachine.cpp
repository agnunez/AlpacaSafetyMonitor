#include "RoofStateMachine.h"

// All time comparisons use unsigned subtraction: (uint32_t)(now - start) >= duration.
static inline uint32_t elapsed(uint32_t now, uint32_t start) { return (uint32_t)(now - start); }

static const char* faultReason(DriverFault f)
{
    switch (f) {
        case DriverFault::Overcurrent:    return "driver fault: overcurrent";
        case DriverFault::SenseSaturated: return "driver fault: current sense saturated";
        case DriverFault::Unconfigured:   return "driver fault: unconfigured";
        default:                          return "driver fault";
    }
}

bool RoofStateMachine::Debounce::update(bool raw, uint32_t now, uint32_t ms)
{
    if (!init) {
        init = true;
        stable = last = raw;
        edgeMs = now;
        return false;
    }
    if (raw != last) {
        last = raw;
        edgeMs = now;
    }
    if (raw != stable && elapsed(now, edgeMs) >= ms) {
        stable = raw;
        return raw;   // rising edge of the stable value
    }
    return false;
}

RoofStateMachine::RoofStateMachine(IRoofDriver& driver, IRoofIO& io, const RoofParams& params)
    : _drv(driver), _io(io), _p(params)
{
}

// ---------------------------------------------------------------------------
void RoofStateMachine::begin(uint32_t now)
{
    _begun = true;
    _phase = Phase::Idle;
    _motorOn = false;
    setBeacon(false);

    if (_p.driver_type == DriverType::None) {
        _cause = ErrorCause::Unconfigured;
        setStatus(ShutterStatus::Error, "unconfigured");
        return;
    }

    _eo.update(_io.readEndstopOpen(),   now, _p.debounce_ms);
    _ec.update(_io.readEndstopClosed(), now, _p.debounce_ms);
    _bo.update(_p.button_open_enabled  ? _io.readButtonOpen()  : false, now, _p.debounce_ms);
    _bc.update(_p.button_close_enabled ? _io.readButtonClose() : false, now, _p.debounce_ms);
    _stop.update(_p.button_stop_enabled ? _io.readButtonStop() : false, now, _p.debounce_ms);

    deriveFromEndstops(now);
    if (_onPersist) _onPersist(_status);
}

void RoofStateMachine::deriveFromEndstops(uint32_t)
{
    if (_eo.stable && _ec.stable)  { _cause = ErrorCause::BothEndstops; setStatus(ShutterStatus::Error, "both endstops active"); }
    else if (_eo.stable)           setStatus(ShutterStatus::Open,   "endstop");
    else if (_ec.stable)           setStatus(ShutterStatus::Closed, "endstop");
    else                           { _cause = ErrorCause::Unknown; setStatus(ShutterStatus::Error, "position unknown"); }
}

// ---------------------------------------------------------------------------
void RoofStateMachine::setStatus(ShutterStatus s, const char* reason)
{
    _reason = reason ? reason : "";
    if (s != ShutterStatus::Error) _cause = ErrorCause::None;
    if (s == _status) return;
    _status = s;
    if (_onPersist &&
        (s == ShutterStatus::Open || s == ShutterStatus::Closed || s == ShutterStatus::Error)) {
        _onPersist(s);
    }
    if (_onChange) _onChange(s, _reason);
}

void RoofStateMachine::setBeacon(bool on)
{
    if (_beaconInit && on == _beacon) return;
    _beaconInit = true;
    _beacon = on;
    _io.setBeacon(on);
}

void RoofStateMachine::stopMotor(uint32_t now)
{
    if (_motorOn) {
        _drv.drive(DriveCmd::Stop, now);
        _motorOn = false;
        _lastDirValid = true;
        _lastDir = _target;
        _lastStopMs = now;
    }
}

void RoofStateMachine::enterError(const char* reason, uint32_t now, ErrorCause cause)
{
    _cause = cause;
    _drv.emergencyStop();
    if (_motorOn) {
        _motorOn = false;
        _lastDirValid = true;
        _lastDir = _target;
        _lastStopMs = now;
    }
    _phase = Phase::Idle;
    _target = DriveCmd::Stop;
    _pendingCmd = DriveCmd::Stop;
    _retryDone = false;
    setStatus(ShutterStatus::Error, reason);
}

void RoofStateMachine::finishMove(ShutterStatus s, const char* reason, uint32_t now)
{
    stopMotor(now);
    _phase = Phase::Idle;
    _target = DriveCmd::Stop;
    _retryDone = false;
    setStatus(s, reason);
}

void RoofStateMachine::startDriving(uint32_t now)
{
    _drv.drive(_target, now);
    _motorOn = true;
    _motorStartMs = now;
    _phase = Phase::Driving;
    _lastDirValid = true;
    _lastDir = _target;
    _startSideActive = (_target == DriveCmd::Open) ? _ec.stable : _eo.stable;
}

bool RoofStateMachine::reversalWaiting(uint32_t now) const
{
    return _lastDirValid && !_motorOn && _lastDir != _target &&
           elapsed(now, _lastStopMs) < _p.reversal_ms;
}

// ---------------------------------------------------------------------------
// Override (RAM only)
// ---------------------------------------------------------------------------
void RoofStateMachine::setOverride(bool on, uint32_t now)
{
    _overrideOn = on;
    _overrideSinceMs = now;
}

bool RoofStateMachine::overrideActiveInternal(uint32_t now) const
{
    return _overrideOn && elapsed(now, _overrideSinceMs) < _p.override_expiry_ms;
}

bool RoofStateMachine::overrideActive(uint32_t now) const
{
    return overrideActiveInternal(now);
}

// ---------------------------------------------------------------------------
// Commands (validate + set pending; applied in update())
// ---------------------------------------------------------------------------
DomeCommandResult RoofStateMachine::checkCommon(bool isOpen, uint32_t now)
{
    if (_p.driver_type == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (_p.button_stop_enabled && _stop.stable) return DomeCommandResult::Faulted;
    if (_eo.stable && _ec.stable) return DomeCommandResult::Faulted;

    if (isOpen) {
        bool safe = _isSafe ? _isSafe() : false;
        if (!safe && !overrideActiveInternal(now)) return DomeCommandResult::BlockedBySafety;
    }

    ShutterStatus done = isOpen ? ShutterStatus::Open : ShutterStatus::Closed;
    DriveCmd want = isOpen ? DriveCmd::Open : DriveCmd::Close;
    if (_status == done) return DomeCommandResult::NoOp;
    if (isMoving() && _target == want && _pendingCmd == DriveCmd::Stop) return DomeCommandResult::NoOp;
    if (_pendingCmd == want) return DomeCommandResult::NoOp;
    return DomeCommandResult::Accepted;
}

DomeCommandResult RoofStateMachine::open(uint32_t now)
{
    DomeCommandResult r = checkCommon(true, now);
    if (r == DomeCommandResult::Accepted) _pendingCmd = DriveCmd::Open;
    return r;
}

DomeCommandResult RoofStateMachine::close(uint32_t now)
{
    DomeCommandResult r = checkCommon(false, now);
    if (r == DomeCommandResult::Accepted) _pendingCmd = DriveCmd::Close;
    return r;
}

DomeCommandResult RoofStateMachine::abort()
{
    if (_p.driver_type == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (!_drv.canStopMidTravel()) return DomeCommandResult::NotSupported;
    if (!isMoving() && _pendingCmd == DriveCmd::Stop) return DomeCommandResult::NoOp;
    _pendingAbort = true;
    return DomeCommandResult::Accepted;
}

DomeCommandResult RoofStateMachine::clearError()
{
    if (_p.driver_type == DriverType::None) return DomeCommandResult::HardwareNotConfigured;
    if (isMoving()) return DomeCommandResult::Busy;
    if (_p.button_stop_enabled && _stop.stable) return DomeCommandResult::Faulted;
    if (_status != ShutterStatus::Error) return DomeCommandResult::NoOp;
    _pendingClear = true;
    return DomeCommandResult::Accepted;
}

// ---------------------------------------------------------------------------
void RoofStateMachine::acceptMove(DriveCmd cmd, uint32_t now)
{
    ShutterStatus st = (cmd == DriveCmd::Open) ? ShutterStatus::Opening : ShutterStatus::Closing;
    switch (_phase) {
        case Phase::Idle:
            _target = cmd;
            _retryDone = false;
            _phase = Phase::PreWarn;
            _phaseStartMs = now;
            setStatus(st, "command");
            break;
        case Phase::PreWarn:
            _target = cmd;
            _phaseStartMs = now;
            setStatus(st, "command (changed)");
            break;
        case Phase::Reversal:
            _target = cmd;
            _retryDone = false;
            setStatus(st, "command (changed)");
            break;
        case Phase::RetryPause:
            _target = cmd;
            _retryDone = false;
            _phase = Phase::Reversal;
            setStatus(st, "reverse during retry pause");
            break;
        case Phase::Driving:
            if (cmd == _target) break;
            if (_drv.canStopMidTravel()) {
                stopMotor(now);              // records last direction + stop time
                _target = cmd;
                _retryDone = false;
                _phase = Phase::Reversal;
            } else {
                // Kit reverses by itself on the opposite level; no dead time possible
                _target = cmd;
                _retryDone = false;
                _lastDirValid = false;
                startDriving(now);
            }
            setStatus(st, "reverse");
            break;
    }
}

void RoofStateMachine::consumePending(uint32_t now)
{
    if (_pendingAbort) {
        _pendingAbort = false;
        _pendingCmd = DriveCmd::Stop;
        if (isMoving()) enterError("aborted", now, ErrorCause::Aborted);
        return;
    }

    if (_pendingClear) {
        _pendingClear = false;
        if (!isMoving()) {
            _drv.clearFault();
            _faultHandled = false;
            deriveFromEndstops(now);
        }
    }

    if (_pendingCmd != DriveCmd::Stop) {
        DriveCmd cmd = _pendingCmd;
        _pendingCmd = DriveCmd::Stop;
        bool isOpen = (cmd == DriveCmd::Open);

        if (_p.button_stop_enabled && _stop.stable) return;
        if (_eo.stable && _ec.stable) return;

        if (_drv.fault() != DriverFault::None) {
            // explicit user command clears a latched driver fault
            _drv.clearFault();
            _faultHandled = false;
            if (_drv.fault() != DriverFault::None) return;
        }
        if (isOpen) {
            bool safe = _isSafe ? _isSafe() : false;
            if (!safe && !overrideActiveInternal(now)) return;
        }
        if (_status == (isOpen ? ShutterStatus::Open : ShutterStatus::Closed)) return;
        if (isMoving() && _target == cmd) return;

        if (_status == ShutterStatus::Error && _phase == Phase::Idle) {
            // Already at the target end: just re-derive the state, no motion
            if ((isOpen && _eo.stable && !_ec.stable) || (!isOpen && _ec.stable && !_eo.stable)) {
                deriveFromEndstops(now);
                return;
            }
        }
        acceptMove(cmd, now);
    }
}

// ---------------------------------------------------------------------------
void RoofStateMachine::runPhase(uint32_t now)
{
    if (_phase == Phase::PreWarn) {
        if (elapsed(now, _phaseStartMs) >= _p.prewarn_ms) _phase = Phase::Reversal;
    }
    if (_phase == Phase::Reversal) {
        if (!reversalWaiting(now)) startDriving(now);
    }
    if (_phase == Phase::RetryPause) {
        if (elapsed(now, _phaseStartMs) >= _p.retry_pause_ms) {
            if (!reversalWaiting(now)) startDriving(now);
        }
    }
    if (_phase == Phase::Driving) {
        bool toOpen = (_target == DriveCmd::Open);
        bool targetEnd = toOpen ? _eo.stable : _ec.stable;
        bool startSide = toOpen ? _ec.stable : _eo.stable;
        uint32_t el = elapsed(now, _motorStartMs);

        if (targetEnd) {
            if (_startSideActive && el < _p.min_travel_ms) {
                enterError("endstop reached too fast", now, ErrorCause::Plausibility);
                return;
            }
            finishMove(toOpen ? ShutterStatus::Open : ShutterStatus::Closed, "endstop", now);
            return;
        }
        if (_startSideActive && startSide && el >= _p.endstop_release_ms) {
            enterError("start endstop not released", now, ErrorCause::Plausibility);
            return;
        }
        if (el >= _p.move_timeout_ms) {
            stopMotor(now);
            if (_drv.canRetryAfterTimeout() && !_retryDone) {
                _retryDone = true;
                _phase = Phase::RetryPause;
                _phaseStartMs = now;
                _reason = "move timeout, retrying";
            } else {
                enterError("move timeout", now, ErrorCause::Timeout);
            }
        }
    }
}

// ---------------------------------------------------------------------------
void RoofStateMachine::update(uint32_t now)
{
    if (!_begun || _p.driver_type == DriverType::None) return;

    // 1) debounce inputs
    _eo.update(_io.readEndstopOpen(),   now, _p.debounce_ms);
    _ec.update(_io.readEndstopClosed(), now, _p.debounce_ms);
    bool boEdge = _bo.update(_p.button_open_enabled  ? _io.readButtonOpen()  : false, now, _p.debounce_ms);
    bool bcEdge = _bc.update(_p.button_close_enabled ? _io.readButtonClose() : false, now, _p.debounce_ms);
    _stop.update(_p.button_stop_enabled ? _io.readButtonStop() : false, now, _p.debounce_ms);

    // housekeeping: forget stale reversal info / expired override (wrap safe)
    if (_lastDirValid && !_motorOn && elapsed(now, _lastStopMs) >= _p.reversal_ms) _lastDirValid = false;
    if (_overrideOn && !overrideActiveInternal(now)) _overrideOn = false;

    // 2) STOP button has priority over everything
    bool stopActive = _p.button_stop_enabled && _stop.stable;
    if (stopActive) {
        _drv.emergencyStop();
        _pendingCmd = DriveCmd::Stop;
        _pendingAbort = false;
        _pendingClear = false;
        if (!_stopLatched || _phase != Phase::Idle) {
            _stopLatched = true;
            enterError("STOP pressed", now, ErrorCause::StopPressed);
        }
        setBeacon(false);
        return;
    }
    _stopLatched = false;

    // 3) local OPEN/CLOSE buttons (rising edge) share the remote command path
    if (boEdge && !_bc.stable) open(now);
    else if (bcEdge && !_bo.stable) close(now);

    // 4) driver fault: stop, Error, no automatic retry
    DriverFault f = _drv.fault();
    if (f == DriverFault::None) {
        _faultHandled = false;
    } else if (!_faultHandled) {
        _faultHandled = true;
        enterError(faultReason(f), now, ErrorCause::DriverFault);
    }

    // 5) both endstops active: Error, refuse to drive
    if (_eo.stable && _ec.stable) {
        _pendingCmd = DriveCmd::Stop;
        if (_status != ShutterStatus::Error || _phase != Phase::Idle) {
            enterError("both endstops active", now, ErrorCause::BothEndstops);
        }
    }

    // 6) pending commands
    consumePending(now);

    // 7) motion phases
    runPhase(now);

    // 8) idle plausibility: opposite endstop asserted while at rest in a known state
    if (_phase == Phase::Idle) {
        if (_status == ShutterStatus::Closed && _eo.stable)
            enterError("open endstop active while closed", now, ErrorCause::Plausibility);
        else if (_status == ShutterStatus::Open && _ec.stable)
            enterError("closed endstop active while open", now, ErrorCause::Plausibility);
    }

    // 9) beacon: on while a move is in progress; blinks (1 Hz) when idle with alarm; else off
    bool beacon = isMoving();
    if (!beacon && _alarmBeacon) beacon = ((now >> 9) & 1u) == 0;   // 512 ms half period (wrap safe)
    setBeacon(beacon);
}
