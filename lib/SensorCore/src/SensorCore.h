// SensorCore -- pure C++14 sensor logic (no Arduino dependencies, native-testable):
// measurement table, health state machine, provider selection, SQM conversion.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace sensorcore {

// ---------------------------------------------------------------------------
// Measurements (order == table order; Count is the number of entries)
// ---------------------------------------------------------------------------
enum class Measurement : uint8_t {
    Temperature, Humidity, Pressure, DewPoint, SkyTemperature, CloudCover,
    SkyBrightness, SkyQuality, RainRate, WindSpeed, WindGust, WindDirection,
    StarFWHM,
    Count
};

constexpr size_t kMeasurementCount = static_cast<size_t>(Measurement::Count);

struct MeasurementInfo {
    Measurement m;
    const char* property;   // Alpaca ObservingConditions property, lowercase (lookup key)
    const char* alpacaName; // Alpaca property name in its canonical case (DeviceState)
    const char* jsonKey;    // key in health JSON / MQTT
    const char* unit;
};

constexpr MeasurementInfo kMeasurementTable[kMeasurementCount] = {
    { Measurement::Temperature,    "temperature",    "Temperature",    "temperature",    "degC" },
    { Measurement::Humidity,       "humidity",       "Humidity",       "humidity",       "%" },
    { Measurement::Pressure,       "pressure",       "Pressure",       "pressure",       "hPa" },
    { Measurement::DewPoint,       "dewpoint",       "DewPoint",       "dewpoint",       "degC" },
    { Measurement::SkyTemperature, "skytemperature", "SkyTemperature", "sky_temp",       "degC" },
    { Measurement::CloudCover,     "cloudcover",     "CloudCover",     "cloud_cover",    "%" },
    { Measurement::SkyBrightness,  "skybrightness",  "SkyBrightness",  "sky_brightness", "lux" },
    { Measurement::SkyQuality,     "skyquality",     "SkyQuality",     "sky_quality",    "mag/arcsec2" },
    { Measurement::RainRate,       "rainrate",       "RainRate",       "rain_rate",      "mm/h" },
    { Measurement::WindSpeed,      "windspeed",      "WindSpeed",      "wind_speed",     "m/s" },
    { Measurement::WindGust,       "windgust",       "WindGust",       "wind_gust",      "m/s" },
    { Measurement::WindDirection,  "winddirection",  "WindDirection",  "wind_direction", "deg" },
    { Measurement::StarFWHM,       "starfwhm",       "StarFWHM",       "star_fwhm",      "arcsec" },
};

constexpr uint32_t measurementBit(Measurement m) { return 1u << static_cast<uint8_t>(m); }
inline const MeasurementInfo& measurementInfo(Measurement m) { return kMeasurementTable[static_cast<size_t>(m)]; }

// Case-insensitive lookup by Alpaca property name. False if unknown.
bool measurementFromProperty(const char* name, Measurement& out);

// ---------------------------------------------------------------------------
// Health state machine (injected time, wrap-safe uint32 millis)
// ---------------------------------------------------------------------------
enum class HealthState : uint8_t { OK = 0, DEGRADED = 1, FAILED = 2 };

class SensorHealthTracker {
public:
    static constexpr uint16_t kDegradedThreshold    = 1;      // consecutive failures
    static constexpr uint16_t kFailedThreshold      = 5;
    static constexpr uint32_t kReconnectIntervalMs  = 10000;

    void onSuccess(uint32_t now) { _fails = 0; _hasData = true; _lastSuccessMs = now; }
    void onFailure()             { if (_fails < 0xFFFF) _fails++; }
    // A (re)initialisation succeeded: clears the failure count, keeps data state
    void onReconnected()         { _fails = 0; }

    HealthState state() const {
        if (_fails >= kFailedThreshold)   return HealthState::FAILED;
        if (_fails >= kDegradedThreshold) return HealthState::DEGRADED;
        return HealthState::OK;
    }
    uint16_t consecutiveFailures() const { return _fails; }
    bool     hasData()             const { return _hasData; }
    uint32_t lastSuccessMs()       const { return _lastSuccessMs; }
    uint32_t ageMs(uint32_t now)   const { return now - _lastSuccessMs; }
    // No data yet, or last success older than limitMs
    bool isStale(uint32_t now, uint32_t limitMs) const { return !_hasData || ageMs(now) > limitMs; }

    // Reconnect backoff: true (and the attempt is recorded) at most every kReconnectIntervalMs
    bool reconnectDue(uint32_t now) {
        if ((uint32_t)(now - _lastReconnectAttemptMs) < kReconnectIntervalMs) return false;
        _lastReconnectAttemptMs = now;
        return true;
    }

private:
    uint16_t _fails = 0;
    bool     _hasData = false;
    uint32_t _lastSuccessMs = 0;
    uint32_t _lastReconnectAttemptMs = 0;
};

// NaN-safe inclusive range check (NaN -> false)
inline bool inRange(float v, float lo, float hi) { return v >= lo && v <= hi; }

// ---------------------------------------------------------------------------
// Provider selection. Registration order IS the priority.
// ---------------------------------------------------------------------------
struct ProviderInfo {
    uint32_t provides;   // bitmask of measurementBit()
    bool     healthy;
    bool     hasValue;   // a cached value for the requested measurement exists
    uint32_t ageMs;
};
constexpr uint32_t kNoAgeLimit = 0xFFFFFFFFu;

// Index of the first provider that provides m, is healthy, has a value and is not older
// than maxAgeMs; -1 if none.
int selectProvider(const ProviderInfo* list, size_t n, Measurement m, uint32_t maxAgeMs = kNoAgeLimit);

// ---------------------------------------------------------------------------
// Sky quality
// ---------------------------------------------------------------------------
// The calibration offset is a runtime setting (hardware.sqm_offset), passed to sqmFromLux().

// mag/arcsec^2 = log10(lux/108000) / -0.4 + offset. NaN for lux <= 0, non-finite or saturated.
float sqmFromLux(float lux, float offset, bool saturated = false);

} // namespace sensorcore
