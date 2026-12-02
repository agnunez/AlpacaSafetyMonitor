#include "RoofSupervisor.h"
#include <string.h>
#include <stdio.h>

static inline uint32_t elapsed(uint32_t now, uint32_t start) { return (uint32_t)(now - start); }

const char* RoofSupervisor::effName(EffSafety e)
{
    switch (e) {
        case EffSafety::Safe:   return "safe";
        case EffSafety::Unsafe: return "unsafe";
        default:                return "unknown";
    }
}

void RoofSupervisor::begin(uint32_t bootMs)
{
    _bootMs = bootMs;
    _seenValid = false;
    _attempts = 0;
    _errValid = false;
    _alarm = false;
    _clearedPending = false;
    _alarmReason[0] = '\0';
}

void RoofSupervisor::manualRecovery()
{
    _attempts = 0;
    _errValid = false;
    if (_alarm) {
        _alarm = false;
        _clearedPending = true;
        _alarmReason[0] = '\0';
    }
}

void RoofSupervisor::resetState(SupervisorOutput& o)
{
    _attempts = 0;
    _errValid = false;
    if (_alarm) {
        _alarm = false;
        _alarmReason[0] = '\0';
        o.alarmCleared = true;
    }
}

void RoofSupervisor::raiseAlarm(const char* text, SupervisorOutput& o)
{
    if (_alarm) return;
    _alarm = true;
    snprintf(_alarmReason, sizeof(_alarmReason), "ALARM: %s", text);
    o.alarmRaised = true;
}

void RoofSupervisor::handleError(const SupervisorInput& in, SupervisorOutput& o)
{
    if (!_errValid) { _errValid = true; _errSinceMs = in.now; }

    // Classify: limit = number of automatic close attempts allowed (0 = alarm at once)
    uint32_t limit = 0;
    const char* why = "roof fault";
    switch (in.cause) {
        case ErrorCause::DriverFault:
            if (in.fault == DriverFault::Overcurrent) { limit = 1; why = "overcurrent, retry failed"; }
            else { limit = 0; why = "driver fault"; }
            break;
        case ErrorCause::BothEndstops: why = "both endstops active"; break;
        case ErrorCause::Plausibility: why = "endstop plausibility fault"; break;
        case ErrorCause::StopPressed:  why = "STOP pressed"; break;
        case ErrorCause::Unconfigured: why = "roof unconfigured"; break;
        case ErrorCause::Timeout:      limit = _p.supervisor_max_attempts; why = "close failed (timeout)"; break;
        case ErrorCause::Unknown:      limit = _p.supervisor_max_attempts; why = "close failed (position unknown)"; break;
        case ErrorCause::Aborted:
        case ErrorCause::None:
        default:                       limit = _p.supervisor_max_attempts; why = "close failed"; break;
    }

    if (_attempts >= limit) {
        raiseAlarm(why, o);
        return;
    }
    // Position unknown with no attempt yet (boot): try at once; otherwise wait the backoff
    bool immediate = (in.cause == ErrorCause::Unknown && _attempts == 0);
    if (immediate || elapsed(in.now, _errSinceMs) >= _p.supervisor_backoff_ms) {
        _attempts++;
        _errSinceMs = in.now;
        o.requestClose = true;
    }
}

SupervisorOutput RoofSupervisor::evaluate(const SupervisorInput& in)
{
    SupervisorOutput o;
    if (_clearedPending) { o.alarmCleared = true; _clearedPending = false; }

    // --- effective safety ---
    if (in.verdict != SafetyIn::Unknown) _seenValid = true;
    if (!_seenValid) {
        o.eff = (elapsed(in.now, _bootMs) < _p.boot_grace_ms) ? EffSafety::Unknown : EffSafety::Unsafe;
        o.safetyAgeMs = 0;
    } else {
        uint32_t age = elapsed(in.now, in.verdictUpdatedMs);
        if ((int32_t)age < 0) age = 0;   // snapshot written a moment after `now` was sampled
        o.safetyAgeMs = age;
        o.eff = (in.verdict == SafetyIn::Safe && age <= _p.stale_safety_ms) ? EffSafety::Safe
                                                                           : EffSafety::Unsafe;
    }

    if (_p.driver_type == DriverType::None) {     // no roof: only the safety computation
        o.alarm = false;
        return o;
    }

    if (o.eff == EffSafety::Safe || in.status == ShutterStatus::Closed) {
        resetState(o);
    } else if (o.eff == EffSafety::Unsafe && !in.overrideActive) {
        switch (in.status) {
            case ShutterStatus::Closing:
                _errValid = false;
                break;
            case ShutterStatus::Open:
            case ShutterStatus::Opening:
                _errValid = false;
                o.requestClose = true;
                break;
            case ShutterStatus::Error:
                handleError(in, o);
                break;
            default: break;
        }
    } else {
        _errValid = false;   // grace period or override: do nothing
    }

    o.alarm = _alarm;
    return o;
}
