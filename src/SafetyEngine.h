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

// Safe / Unsafe / TransitioningToSafe / TransitioningToUnsafe (see SafetyCore::TransitionTracker)
using SafetyState = safetycore::TransitionState;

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

    // Reported verdict: SAFE while Safe and during the delay_to_close_s grace period
    // (except when the grace is skipped because of lost data, see SafetyCore).
    bool isSafe() const { return _trk.reportsSafe(); }
    SafetyState state() const { return _trk.state; }

    // Collaborators (read-only access for the Alpaca device / diagnostics)
    SensorManager&  sensors()  { return _sensors; }
    SettingsManager& settings() { return _settings; }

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
    float timeToOpen()  const { return _trk.timeToOpenS; }
    float timeToClose() const { return _trk.timeToCloseS; }

    // True while a veto metric is invalid / no sensor has valid data (no grace period applies)
    bool noData() const { return _noData; }

    // Weighted aggregation score (0.0 .. 1.0)
    float aggregateScore() const { return _aggregateScore; }

    // True when the metric has fresh, valid sensor data (not failed, not stale)
    bool metricValid(MetricIndex idx) const { return _metricValid[idx]; }

    // Sky-rise / stale-data tunables are runtime settings (SafetyConfig: sky_trend_threshold,
    // stale_min_ms, stale_interval_factor).

    // Convert state enum to string
    static const char* stateToString(SafetyState s);

private:
    SensorManager&  _sensors;
    SettingsManager& _settings;

    safetycore::TransitionTracker _trk;   // state + countdown timers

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
    bool  _noData = true;       // veto metric invalid / no valid sensor (no grace period)

    // Weighted aggregation result
    float _aggregateScore = 0.0f;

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
