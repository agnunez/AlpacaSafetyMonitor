#include "SafetyEngine.h"

SafetyEngine::SafetyEngine(SensorManager& sensors, SettingsManager& settings)
    : _sensors(sensors)
    , _settings(settings)
{
    // Compute trend sample interval from config
    _trendSampleIntervalS = settings.safety().trend_window_s / 12.0f;
}

// ---------------------------------------------------------------------------
// Main entry point -- called every measurement cycle
// ---------------------------------------------------------------------------
void SafetyEngine::update(unsigned long deltaMs)
{
    // 1. Evaluate individual metric hysteresis (invalid sensor data -> metric invalid)
    _evaluateMetrics();

    // 2. Update trend buffers and compute rates
    _updateTrends(deltaMs);

    // 3. Aggregate (vetoes + weighted score) via SafetyCore
    _computeAggregate();

    // Determine instantaneous safety verdict
    bool instantSafe = _aggregateSafe && !_trendForceUnsafe();

    // Re-read timing config each cycle so live changes take effect
    const SafetyConfig& cfg = _settings.safety();
    float deltaSec = deltaMs / 1000.0f;

    // 4. State machine with transition delays
    switch (_state) {
        case SafetyState::SAFE:
            if (!instantSafe) {
                _timeToCloseS = cfg.delay_to_close_s;
                _state = SafetyState::TRANSITIONING_TO_UNSAFE;
                Serial.println(F("# SafetyEngine: SAFE -> TRANSITIONING_TO_UNSAFE"));
            }
            break;

        case SafetyState::UNSAFE:
            if (instantSafe) {
                _timeToOpenS = cfg.delay_to_open_s;
                _state = SafetyState::TRANSITIONING_TO_SAFE;
                Serial.println(F("# SafetyEngine: UNSAFE -> TRANSITIONING_TO_SAFE"));
            }
            break;

        case SafetyState::TRANSITIONING_TO_SAFE:
            if (!instantSafe) {
                // Conditions reverted -- abort transition
                _timeToOpenS = 0.0f;
                _state = SafetyState::UNSAFE;
                Serial.println(F("# SafetyEngine: TRANSITIONING_TO_SAFE aborted -> UNSAFE"));
            } else {
                _timeToOpenS -= deltaSec;
                if (_timeToOpenS <= 0.0f) {
                    _timeToOpenS = 0.0f;
                    _state = SafetyState::SAFE;
                    Serial.println(F("# SafetyEngine: Transition complete -> SAFE"));
                }
            }
            break;

        case SafetyState::TRANSITIONING_TO_UNSAFE:
            if (instantSafe) {
                // Conditions recovered -- abort transition
                _timeToCloseS = 0.0f;
                _state = SafetyState::SAFE;
                Serial.println(F("# SafetyEngine: TRANSITIONING_TO_UNSAFE aborted -> SAFE"));
            } else {
                _timeToCloseS -= deltaSec;
                if (_timeToCloseS <= 0.0f) {
                    _timeToCloseS = 0.0f;
                    _state = SafetyState::UNSAFE;
                    Serial.println(F("# SafetyEngine: Transition complete -> UNSAFE"));
                }
            }
            break;
    }

    // Publish lock-free snapshot (Unknown until at least one sensor produced valid data)
    {
        bool haveData = (_snapVerdict.load(std::memory_order_acquire) != (uint8_t)SafetyVerdict::Unknown) ||
                        _anyValid;
        if (haveData) {
            _snapVerdict.store((uint8_t)(_state == SafetyState::SAFE ? SafetyVerdict::Safe
                                                                     : SafetyVerdict::Unsafe),
                               std::memory_order_release);
        }
        _snapUpdatedMs.store((uint32_t)millis(), std::memory_order_release);
    }
}

// A measurement is usable when a healthy (not FAILED) sensor provides a finite value
// and that data is fresh (last successful read within max(stale_interval_factor x measure interval, stale_min_ms))).
// ---------------------------------------------------------------------------
bool SafetyEngine::_fetch(sensorcore::Measurement m, float& v) const
{
    uint32_t age = 0; const char* name = nullptr;
    if (!_sensors.read(m, v, age, name)) return false;
    if (isnan(v)) return false;
    const SafetyConfig& cfg = _settings.safety();
    unsigned long limit = (unsigned long)cfg.stale_interval_factor * (unsigned long)_settings.hardware().measure_interval_ms;
    if (limit < cfg.stale_min_ms) limit = cfg.stale_min_ms;
    return age <= limit;
}

// ---------------------------------------------------------------------------
// Hysteresis evaluation for each metric
// ---------------------------------------------------------------------------
void SafetyEngine::_evaluateMetrics()
{
    using namespace safetycore;
    const SafetyConfig& cfg = _settings.safety();
    using sensorcore::Measurement;
    float temp = NAN, sky = NAN, hum = NAN, dew = NAN;
    bool tOk = _fetch(Measurement::Temperature,    temp);
    bool sOk = _fetch(Measurement::SkyTemperature, sky);
    bool hOk = _fetch(Measurement::Humidity,       hum);
    bool dOk = _fetch(Measurement::DewPoint,       dew);
    if (!tOk) temp = NAN;
    if (!sOk) sky  = NAN;
    if (!hOk) hum  = NAN;
    const float dewMargin = (tOk && dOk) ? temp - dew : NAN;

    struct Def {
        const SafetyThreshold* th;
        bool sensorOk;
        float value;
        Direction dir;
    } defs[METRIC_COUNT] = {
        { &cfg.temperature, tOk, temp,      Direction::SafeAbove },
        { &cfg.sky_temp,    sOk, sky,       Direction::SafeBelow },
        { &cfg.humidity,    hOk, hum,       Direction::SafeBelow },
        { &cfg.dew_margin,  tOk && dOk, dewMargin, Direction::SafeAbove },
    };

    _anyValid = false;
    for (uint8_t i = 0; i < METRIC_COUNT; i++) {
        bool valid = defs[i].sensorOk && !isnan(defs[i].value);
        _metricValid[i] = valid;
        _metricValue[i] = defs[i].value;
        if (valid) {
            bool swapped = false;
            _metricSafe[i] = hysteresisStep(_metricSafe[i], defs[i].value,
                                            defs[i].th->arm_value, defs[i].th->disarm_value,
                                            defs[i].dir, &swapped);
            if (swapped && !_metricSwapped[i]) {
                Serial.printf("# SafetyEngine: metric %u arm/disarm reversed -- treated as swapped\n", (unsigned)i);
            }
            _metricSwapped[i] = swapped;
            if (defs[i].th->enabled) _anyValid = true;
        } else {
            // No trustworthy data: not safe; must cross arm again once data returns
            _metricSafe[i] = false;
        }
    }
}

// ---------------------------------------------------------------------------
// Aggregation via SafetyCore (veto metrics + weighted advisory metrics)
// ---------------------------------------------------------------------------
void SafetyEngine::_computeAggregate()
{
    const SafetyConfig& cfg = _settings.safety();
    const SafetyThreshold* thresholds[METRIC_COUNT] = {
        &cfg.temperature, &cfg.sky_temp, &cfg.humidity, &cfg.dew_margin
    };

    safetycore::MetricInput in[METRIC_COUNT];
    for (uint8_t i = 0; i < METRIC_COUNT; i++) {
        in[i].enabled = thresholds[i]->enabled;
        in[i].veto    = thresholds[i]->veto;
        in[i].weight  = thresholds[i]->weight;
        in[i].safe    = _metricSafe[i];
        in[i].valid   = _metricValid[i];
    }
    safetycore::AggregateResult r = safetycore::aggregate(in, METRIC_COUNT);
    _aggregateScore = r.score;
    _aggregateSafe  = r.safe;
    _vetoTripped    = r.vetoTripped;
}

// ---------------------------------------------------------------------------
// Trend analysis -- sample into circular buffers, compute rates
// ---------------------------------------------------------------------------
void SafetyEngine::_updateTrends(unsigned long deltaMs)
{
    const SafetyConfig& cfg = _settings.safety();

    // Recompute sample interval in case config changed
    _trendSampleIntervalS = cfg.trend_window_s / 12.0f;
    if (_trendSampleIntervalS < 1.0f) _trendSampleIntervalS = 1.0f;

    _trendSampleAccumMs += deltaMs;
    unsigned long intervalMs = (unsigned long)(_trendSampleIntervalS * 1000.0f);

    if (_trendSampleAccumMs >= intervalMs) {
        _trendSampleAccumMs %= intervalMs;   // keep the remainder

        // Invalid / stale data is stored as NaN (ignored by the regression)
        _timeHistory.add((uint32_t)millis());
        _tempHistory.add(_metricValid[METRIC_TEMPERATURE] ? _metricValue[METRIC_TEMPERATURE] : NAN);
        _humidHistory.add(_metricValid[METRIC_HUMIDITY]   ? _metricValue[METRIC_HUMIDITY]    : NAN);
        _skyHistory.add(_metricValid[METRIC_SKY_TEMP]     ? _metricValue[METRIC_SKY_TEMP]    : NAN);
    }

    _tempRate  = _computeRate(_tempHistory);
    _humidRate = _computeRate(_humidHistory);
    _skyRate   = _computeRate(_skyHistory);
}

// Regression slope over actual timestamps; NaN when < 3 valid samples
float SafetyEngine::_computeRate(const CircularBuffer<float, 12>& buf) const
{
    float    v[12];
    uint32_t t[12];
    size_t n = buf.count();
    for (size_t i = 0; i < n; i++) {
        v[i] = buf.at(i);
        t[i] = _timeHistory.at(i);
    }
    return safetycore::trendRatePerMin(v, t, n);
}

// Trend rule: rapid humidity rise (%RH/min, settings trend_threshold) or rapid
// sky temperature rise (degC/min, settings sky_trend_threshold) forces UNSAFE.
// NaN rate (not enough data) => the rule does not fire. _tempRate is exposed
// for diagnostics only (no temperature trend rule).
bool SafetyEngine::_trendForceUnsafe() const
{
    float humThreshold = _settings.safety().trend_threshold;
    if (!isnan(_humidRate) && _humidRate > humThreshold) return true;
    if (!isnan(_skyRate)   && _skyRate   > _settings.safety().sky_trend_threshold) return true;
    return false;
}

// ---------------------------------------------------------------------------
// JSON status snapshot
// ---------------------------------------------------------------------------
void SafetyEngine::statusJson(JsonObject& root) const
{
    const SafetyConfig& cfg = _settings.safety();
    const SafetyThreshold* thresholds[METRIC_COUNT] = {
        &cfg.temperature, &cfg.sky_temp, &cfg.humidity, &cfg.dew_margin
    };
    static const char* const names[METRIC_COUNT] = { "temperature", "sky_temp", "humidity", "dew_margin" };

    root[F("state")] = stateToString(_state);
    root[F("is_safe")] = isSafe();
    root[F("aggregate_score")] = _aggregateScore;

    SafetySnapshot snap = snapshot();
    root[F("verdict")] = (snap.verdict == SafetyVerdict::Safe)   ? "Safe"
                       : (snap.verdict == SafetyVerdict::Unsafe) ? "Unsafe" : "Unknown";
    root[F("veto_tripped")] = _vetoTripped;

    // Old flat per-metric keys (now at the root; "metrics" is the detailed object)
    root[F("temperature_safe")] = _metricSafe[METRIC_TEMPERATURE];
    root[F("sky_temp_safe")]    = _metricSafe[METRIC_SKY_TEMP];
    root[F("humidity_safe")]    = _metricSafe[METRIC_HUMIDITY];
    root[F("dew_margin_safe")]  = _metricSafe[METRIC_DEW_MARGIN];

    // Detailed per-metric status keyed by name (matches what data/www/js/app.js iterates).
    // "value" is omitted when unavailable.
    JsonObject metrics = root.createNestedObject(F("metrics"));
    for (uint8_t i = 0; i < METRIC_COUNT; i++) {
        JsonObject m = metrics.createNestedObject(names[i]);
        if (!isnan(_metricValue[i])) m[F("value")] = _metricValue[i];
        m[F("safe")]    = _metricSafe[i];
        m[F("veto")]    = thresholds[i]->veto;
        m[F("valid")]   = _metricValid[i];
        m[F("enabled")] = thresholds[i]->enabled;
        m[F("thresholds_swapped")] = _metricSwapped[i];
    }

    // Trends (null when there is not enough data)
    JsonObject trends = root.createNestedObject(F("trends"));
    if (!isnan(_tempRate))  trends[F("temp_rate_per_min")]     = _tempRate;
    else                    trends[F("temp_rate_per_min")]     = nullptr;
    if (!isnan(_humidRate)) trends[F("humidity_rate_per_min")] = _humidRate;
    else                    trends[F("humidity_rate_per_min")] = nullptr;
    if (!isnan(_skyRate))   trends[F("sky_temp_rate_per_min")] = _skyRate;
    else                    trends[F("sky_temp_rate_per_min")] = nullptr;
    trends[F("trend_forcing_unsafe")]  = _trendForceUnsafe();

    // Timers
    JsonObject timers = root.createNestedObject(F("timers"));
    timers[F("time_to_open_s")]  = _timeToOpenS;
    timers[F("time_to_close_s")] = _timeToCloseS;
}

// ---------------------------------------------------------------------------
// State enum to string conversion
// ---------------------------------------------------------------------------
const char* SafetyEngine::stateToString(SafetyState s)
{
    switch (s) {
        case SafetyState::SAFE:                     return "SAFE";
        case SafetyState::UNSAFE:                   return "UNSAFE";
        case SafetyState::TRANSITIONING_TO_SAFE:    return "TRANSITIONING_TO_SAFE";
        case SafetyState::TRANSITIONING_TO_UNSAFE:  return "TRANSITIONING_TO_UNSAFE";
        default:                                    return "UNKNOWN";
    }
}
