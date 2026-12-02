#pragma once
#include <Arduino.h>
#include "ISensor.h"
#include "SensorCore.h"
#include "SettingsManager.h"

// Common base for registry sensors. Keeps ONLY health/backoff/lastSuccess (SensorHealthTracker)
// and a cached value set. Concurrency: the tracker and the staging array are owned by the
// loop() task; commit*() copies them into a published snapshot under a portMUX spinlock
// (a few dozen bytes copied, never any I2C under the lock). Readers (Alpaca task, loop)
// use snapshot()/value()/health()... which copy under the same lock.
class SensorBase : public ISensor {
public:
    // Bitmask over sensorcore::Measurement (measurementBit)
    virtual uint32_t provides() const = 0;

    // Re-read address etc. from settings (called before re-begin on I2C reconfigure)
    virtual void applyConfig(const HardwareConfig&) {}

    // CACHED value only (never touches I2C). False when there is no finite value.
    bool value(sensorcore::Measurement m, float& v) const;

    // Consistent copy of value + health + last success time under one lock.
    // Returns true when a finite value exists (health is reported separately).
    bool snapshot(sensorcore::Measurement m, float& v, uint32_t& lastSuccessMs,
                  SensorHealth& h, bool& hasData) const;

    // ISensor (thread-safe, from the published snapshot)
    SensorHealth health() const override;
    uint16_t     consecutiveFailures() const override;
    uint32_t     lastSuccessMs() const override;
    bool         hasValidData() const override;
    bool         tryReconnect() override;   // honours the 10 s backoff

protected:
    SensorBase();

    // loop()-context only:
    void stage(sensorcore::Measurement m, float v) { _stage[(size_t)m] = v; }
    void commitSuccess();          // tracker.onSuccess(now) + publish staged values
    void commitFailure();          // tracker.onFailure() + publish health
    void commitNoValue();          // staged values -> NaN, publish (no success/failure)
    void commitReconnected();      // begin() succeeded: clear failure count
    uint32_t _totalReads = 0;
    uint32_t _failedReads = 0;

private:
    struct Pub {
        float    v[sensorcore::kMeasurementCount];
        uint32_t lastSuccessMs = 0;
        uint16_t fails = 0;
        uint8_t  health = 0;
        bool     hasData = false;
    };
    sensorcore::SensorHealthTracker _tracker;   // loop() only
    float _stage[sensorcore::kMeasurementCount];
    Pub   _pub;
    mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;

    void _publish(bool withValues);
};
