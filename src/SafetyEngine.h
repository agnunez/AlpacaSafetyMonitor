#pragma once
#include <Arduino.h>
#include <atomic>
#include <ArduinoJson.h>
#include "CircularBuffer.h"
#include "SensorManager.h"
#include "SettingsManager.h"
#include "SafetyCore.h"

// Metric indices for the _metricSafe array
enum MetricIndex : uint8_t {
    METRIC_TEMPERATURE = 0,
    METRIC_SKY_TEMP    = 1,
    METRIC_HUMIDITY    = 2,
    METRIC_DEW_MARGIN  = 3,
    METRIC_COUNT       = 4
};

enum class SafetyState : uint8_t {
    SAFE,
    UNSAFE,
    TRANSITIONING_TO_SAFE,
    TRANSITIONING_TO_UNSAFE
};

// Thread-safe verdict snapshot (contract for consumers on other tasks).
enum class SafetyVerdict : uint8_t { Unknown, Safe, Unsafe };

struct SafetySnapshot {
    SafetyVerdict verdict;
    uint32_t      updatedMs;   // millis() of the last completed update()
};

class SafetyEngine {
public:
    SafetyEngine(SensorManager& sensors, SettingsManager& settings);

    // Main evaluation method -- call every measurement cycle
    void update(unsigned long deltaMs);

    // Overall safety result
    bool isSafe() const { return _state == SafetyState::SAFE; }
    SafetyState state() const { return _state; }

    // Lock-free snapshot of the last completed update(); Unknown until the first update completes
    SafetySnapshot snapshot() const {
        SafetySnapshot s;
        s.verdict   = (SafetyVerdict)_snapVerdict.load(std::memory_order_acquire);
        s.updatedMs = _snapUpdatedMs.load(std::memory_order_acquire);
        return s;
    }

    // JSON status snapshot for diagnostics / web UI
    void statusJson(JsonObject& root) const;

    // Accessor for individual metric status
    bool metricSafe(MetricIndex idx) const { return _metricSafe[idx]; }

    // Trend rates (units / minute)
    float tempTrend()     const { return _tempRate; }
    float humidityTrend() const { return _humidRate; }
    float skyTempTrend()  const { return _skyRate; }

    // Transition timer accessors (seconds remaining)
    float timeToOpen()  const { return _timeToOpenS; }
    float timeToClose() const { return _timeToCloseS; }

    // Weighted aggregation score (0.0 .. 1.0)
    float aggregateScore() const { return _aggregateScore; }

    // True when the metric has fresh, valid sensor data (not failed, not stale)
    bool metricValid(MetricIndex idx) const { return _metricValid[idx]; }

    // Tunables not (yet) in SettingsManager -- candidates for configuration
    static constexpr float         kTrendThresholdCPerMin = 1.0f;     // sky rise, degC per minute
    static constexpr unsigned long kStaleMinMs            = 60000UL;  // stale after max(this, 3x interval)
    static constexpr unsigned long kStaleIntervalFactor   = 3;

    // Convert state enum to string
    static const char* stateToString(SafetyState s);

    // Public references so device classes can read sensors/settings for JSON
    SensorManager&  _sensors;
    SettingsManager& _settings;

private:

    SafetyState _state = SafetyState::UNSAFE;

    std::atomic<uint8_t>  _snapVerdict{0};     // SafetyVerdict
    std::atomic<uint32_t> _snapUpdatedMs{0};

    // Per-metric hysteresis state -- true = currently considered safe
    bool  _metricSafe[METRIC_COUNT]    = { false, false, false, false };
    bool  _metricValid[METRIC_COUNT]   = { false, false, false, false };
    bool  _metricSwapped[METRIC_COUNT] = { false, false, false, false };
    float _metricValue[METRIC_COUNT]   = { NAN, NAN, NAN, NAN };
    bool  _aggregateSafe = false;
    bool  _anyValid = false;
    bool  _vetoTripped = false;

    // Weighted aggregation result
    float _aggregateScore = 0.0f;

    // Transition delay timers (seconds, counting down)
    float _timeToOpenS  = 0.0f;  // UNSAFE -> SAFE countdown
    float _timeToCloseS = 0.0f;  // SAFE -> UNSAFE countdown

    // Trend analysis circular buffers -- 12 samples spanning trend_window_s
    CircularBuffer<uint32_t, 12> _timeHistory;   // millis() of each sample
    CircularBuffer<float, 12> _tempHistory;
    CircularBuffer<float, 12> _humidHistory;
    CircularBuffer<float, 12> _skyHistory;

    unsigned long _trendSampleAccumMs = 0;  // ms accumulator for trend sampling
    float _trendSampleIntervalS = 0.0f;    // computed from trend_window_s / 12

    // Rates are NaN while there is not enough data ("no trend verdict")
    float _tempRate  = NAN;  // deg C / min
    float _humidRate = NAN;  // % RH  / min
    float _skyRate   = NAN;  // deg C / min

    // Internal helpers
    void _evaluateMetrics();
    void _computeAggregate();
    void _updateTrends(unsigned long deltaMs);
    float _computeRate(const CircularBuffer<float, 12>& buf) const;
    bool _fetch(sensorcore::Measurement m, float& v) const;   // fresh, healthy, finite
    bool _trendForceUnsafe() const;
};
