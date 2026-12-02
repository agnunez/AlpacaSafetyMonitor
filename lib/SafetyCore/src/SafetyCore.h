// SafetyCore -- pure C++14 safety logic (no Arduino dependencies, native-testable).
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace safetycore {

// ---------------------------------------------------------------------------
// Dew point (Magnus formula, a=17.62, b=243.12). Valid for -45..60 degC.
// Returns NaN when the input is NaN, T is outside the valid range or RH <= 0.
// RH above 100 is clamped to 100.
// ---------------------------------------------------------------------------
constexpr float kMagnusA     = 17.62f;
constexpr float kMagnusB     = 243.12f;
constexpr float kMagnusMinC  = -45.0f;
constexpr float kMagnusMaxC  = 60.0f;
float dewPoint(float tempC, float rhPercent);

// ---------------------------------------------------------------------------
// Aggregate evaluator
// ---------------------------------------------------------------------------
struct MetricInput {
    bool  enabled;
    bool  veto;
    float weight;   // clamped to 0..1 (NaN / negative -> 0)
    bool  safe;     // metric currently considered safe (hysteresis result)
    bool  valid;    // sensor delivered fresh, in-range data
};

struct AggregateResult {
    bool    safe;
    float   score;        // weighted score of valid non-veto metrics (0..1)
    uint8_t activeCount;  // enabled metrics
    uint8_t validCount;   // enabled metrics that are valid
    bool    vetoTripped;  // an enabled veto metric was unsafe or invalid
    bool    noData;       // no enabled metric / none valid / an enabled veto metric is INVALID
                          // (sensor failed, stale or no data): "no data => no grace period"
};

// Rules:
//  - no enabled metric, or all enabled metrics invalid            => Unsafe
//  - any enabled veto metric that is unsafe OR invalid            => Unsafe
//  - else weighted score over enabled, valid, non-veto metrics > 0.5 => Safe
//  - if there is no weighted metric (none valid or total weight 0) but all
//    veto metrics are valid and safe                              => Safe
//  - no veto enabled and no weighted metric valid                 => Unsafe
AggregateResult aggregate(const MetricInput* metrics, size_t n);

float clampWeight(float w);

// ---------------------------------------------------------------------------
// Verdict transition delays (delay_to_close_s / delay_to_open_s)
//
//   Safe --(!safe)--> TransitioningToUnsafe --(delay elapsed)--> Unsafe
//   Unsafe --(safe)--> TransitioningToSafe  --(delay elapsed)--> Safe
//
// The REPORTED verdict (reportsSafe) is SAFE while Safe and while TransitioningToUnsafe: the
// close delay is a grace period during which the observatory still reports safe. Exceptions:
//  - the conditions turned unsafe because of missing data (noData: a veto metric invalid, or no
//    valid sensor at all) -> Unsafe immediately, no grace;
//  - a delay <= 0 (or NaN) means immediate.
// A re-safe during TransitioningToUnsafe cancels the transition; a !safe during
// TransitioningToSafe falls back to Unsafe. Opening is never reported earlier than the open delay.
// The FIRST evaluation with data (noData == false) after boot initialises the state directly
// (safe -> Safe, else Unsafe) without any delay, so a reboot does not need delay_to_open_s again.
// ---------------------------------------------------------------------------
enum class TransitionState : uint8_t {
    Safe,
    Unsafe,
    TransitioningToSafe,
    TransitioningToUnsafe
};

struct TransitionInput {
    bool  instantSafe;      // verdict of this cycle (aggregate && no trend rule firing)
    bool  noData;           // AggregateResult::noData (only meaningful when !instantSafe)
    float deltaS;           // seconds since the previous step
    float delayToOpenS;
    float delayToCloseS;
};

struct TransitionTracker {
    TransitionState state = TransitionState::Unsafe;   // unsafe until proven otherwise
    float timeToOpenS  = 0.0f;                          // remaining, valid while TransitioningToSafe
    float timeToCloseS = 0.0f;                          // remaining, valid while TransitioningToUnsafe
    bool  initialized  = false;                         // first evaluation with data done

    // Returns true when the state changed
    bool step(const TransitionInput& in);
    bool reportsSafe() const {
        return state == TransitionState::Safe || state == TransitionState::TransitioningToUnsafe;
    }
};

// ---------------------------------------------------------------------------
// Hysteresis with arm/disarm normalisation
// ---------------------------------------------------------------------------
enum class Direction : uint8_t {
    SafeAbove,   // safe when value > arm,  unsafe when value < disarm (arm >= disarm)
    SafeBelow    // safe when value < arm,  unsafe when value > disarm (arm <= disarm)
};

struct Thresholds {
    float arm;
    float disarm;
    bool  swapped;   // true if the inputs were reversed and have been swapped
};

// If arm/disarm are reversed relative to the direction they are swapped so the
// metric cannot oscillate every cycle. NaN values are returned untouched.
Thresholds normalizeThresholds(float arm, float disarm, Direction dir);

// One hysteresis step. Value NaN -> returns false (unsafe).
bool hysteresisStep(bool wasSafe, float value, float arm, float disarm,
                    Direction dir, bool* swapped = nullptr);

// ---------------------------------------------------------------------------
// Trend rate (units per minute): least-squares slope over the real timestamps.
// NaN samples are ignored. Needs >= minSamples valid samples and a non-zero
// time span; otherwise returns NaN. NaN means "no trend verdict": callers must
// NOT treat it as safe or as unsafe -- the trend rule simply does not fire.
// timesMs may wrap around (uint32); differences are computed modulo 2^32
// relative to the first valid sample, so samples must be in chronological order.
// ---------------------------------------------------------------------------
float trendRatePerMin(const float* values, const uint32_t* timesMs, size_t n,
                      size_t minSamples = 3);

}  // namespace safetycore
