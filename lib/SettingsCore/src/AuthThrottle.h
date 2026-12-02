#pragma once
// Failed-authentication rate limiter (pure C++14, time injected). Shared by all clients:
// after `maxFailures` failures within `windowMs`, every authentication attempt is refused for
// `lockMs` (the caller answers HTTP 429 with Retry-After).
#include <stdint.h>

namespace settingscore {

class AuthThrottle {
public:
    explicit AuthThrottle(uint8_t maxFailures = 5, uint32_t windowMs = 60000, uint32_t lockMs = 30000)
        : _maxFail(maxFailures), _windowLen(windowMs), _lockLen(lockMs) {}

    // True while the lockout is active
    bool locked(uint32_t now) const {
        return _locked && (int32_t)(_lockUntil - now) > 0;
    }

    // Remaining lockout in milliseconds (0 when not locked)
    uint32_t retryAfterMs(uint32_t now) const {
        return locked(now) ? (uint32_t)(_lockUntil - now) : 0;
    }

    // Registers a failed attempt; returns true when this failure started a lockout
    bool recordFailure(uint32_t now) {
        if (locked(now)) return false;
        _locked = false;
        if (_count == 0 || (uint32_t)(now - _windowStart) > _windowLen) {
            _windowStart = now;
            _count = 0;
        }
        _count++;
        if (_count >= _maxFail) {
            _locked = true;
            _lockUntil = now + _lockLen;
            _count = 0;
            return true;
        }
        return false;
    }

    // A successful authentication clears the failure counter (not an active lockout)
    void recordSuccess() { if (!_locked) _count = 0; }

private:
    uint8_t  _maxFail;
    uint32_t _windowLen;
    uint32_t _lockLen;
    uint8_t  _count = 0;
    uint32_t _windowStart = 0;
    bool     _locked = false;
    uint32_t _lockUntil = 0;
};

} // namespace settingscore
