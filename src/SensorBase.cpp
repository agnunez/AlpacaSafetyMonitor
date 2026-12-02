#include "SensorBase.h"

using namespace sensorcore;

SensorBase::SensorBase()
{
    for (size_t i = 0; i < kMeasurementCount; i++) { _stage[i] = NAN; _pub.v[i] = NAN; }
}

void SensorBase::_publish(bool withValues)
{
    portENTER_CRITICAL(&_mux);
    if (withValues) for (size_t i = 0; i < kMeasurementCount; i++) _pub.v[i] = _stage[i];
    _pub.lastSuccessMs = _tracker.lastSuccessMs();
    _pub.fails   = _tracker.consecutiveFailures();
    _pub.health  = (uint8_t)_tracker.state();
    _pub.hasData = _tracker.hasData();
    portEXIT_CRITICAL(&_mux);
}

void SensorBase::commitSuccess()   { _tracker.onSuccess((uint32_t)millis()); _publish(true); }
void SensorBase::commitFailure()   { _tracker.onFailure(); _publish(false); }
void SensorBase::commitReconnected() { _tracker.onReconnected(); _publish(false); }
void SensorBase::commitNoValue()
{
    for (size_t i = 0; i < kMeasurementCount; i++) _stage[i] = NAN;
    _publish(true);
}

bool SensorBase::snapshot(Measurement m, float& v, uint32_t& lastOk, SensorHealth& h, bool& hasData) const
{
    float x;
    portENTER_CRITICAL(&_mux);
    x       = _pub.v[(size_t)m];
    lastOk  = _pub.lastSuccessMs;
    h       = (SensorHealth)_pub.health;
    hasData = _pub.hasData;
    portEXIT_CRITICAL(&_mux);
    v = x;
    return (provides() & measurementBit(m)) && isfinite(x);
}

bool SensorBase::value(Measurement m, float& v) const
{
    uint32_t t; SensorHealth h; bool d;
    return snapshot(m, v, t, h, d);
}

SensorHealth SensorBase::health() const
{
    portENTER_CRITICAL(&_mux); SensorHealth h = (SensorHealth)_pub.health; portEXIT_CRITICAL(&_mux);
    return h;
}
uint16_t SensorBase::consecutiveFailures() const
{
    portENTER_CRITICAL(&_mux); uint16_t f = _pub.fails; portEXIT_CRITICAL(&_mux);
    return f;
}
uint32_t SensorBase::lastSuccessMs() const
{
    portENTER_CRITICAL(&_mux); uint32_t t = _pub.lastSuccessMs; portEXIT_CRITICAL(&_mux);
    return t;
}
bool SensorBase::hasValidData() const
{
    portENTER_CRITICAL(&_mux); bool d = _pub.hasData; portEXIT_CRITICAL(&_mux);
    return d;
}

bool SensorBase::tryReconnect()
{
    if (!_tracker.reconnectDue((uint32_t)millis())) return false;   // too soon since last attempt
    Serial.printf("# %s: attempting reconnect...\n", name());
    return begin();
}
