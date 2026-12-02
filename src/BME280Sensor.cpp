#include "BME280Sensor.h"
#include "SafetyCore.h"

BME280Sensor::BME280Sensor(TwoWire& wire, uint8_t address)
    : _wire(wire)
    , _address(address)
{
}

bool BME280Sensor::begin()
{
    // Adafruit begin() frees its previous I2C device before re-creating it, so
    // re-calling it on reconnect on the same instance does not leak.
    _initialized = _bme.begin(_address, &_wire);
    if (_initialized) {
        commitReconnected();
        Serial.println(F("# BME280: initialized OK"));
    } else {
        Serial.printf("# BME280: init FAILED at address 0x%02X\n", _address);
    }
    return _initialized;
}

bool BME280Sensor::read()
{
    _totalReads++;

    if (!_initialized) {
        _failedReads++;
        commitFailure();
        return false;
    }

    float t = _bme.readTemperature();
    float h = _bme.readHumidity();
    float p = _bme.readPressure() / 100.0f;   // Pa -> hPa

    // NaN check -- BME280 returns NaN on bus error
    if (isnan(t) || isnan(h) || isnan(p)) {
        _failedReads++;
        commitFailure();
        Serial.println(F("# BME280: NaN detected in reading"));
        return false;
    }

    // Range check -- a floating/garbled bus can return plausible-looking garbage
    using sensorcore::inRange;
    if (!inRange(t, T_MIN_C, T_MAX_C) || !inRange(h, RH_MIN, RH_MAX) || !inRange(p, P_MIN_HPA, P_MAX_HPA)) {
        _failedReads++;
        commitFailure();
        Serial.printf("# BME280: reading out of range (T=%.1f RH=%.1f P=%.1f)\n", t, h, p);
        return false;
    }

    _temperature = t;
    _humidity    = h;
    _pressure    = p;
    _dewpoint    = safetycore::dewPoint(_temperature, _humidity);   // Magnus; NaN if undefined

    using sensorcore::Measurement;
    stage(Measurement::Temperature, _temperature);
    stage(Measurement::Humidity,    _humidity);
    stage(Measurement::Pressure,    _pressure);
    stage(Measurement::DewPoint,    _dewpoint);
    commitSuccess();
    return true;
}

void BME280Sensor::toJson(JsonObject& obj) const
{
    obj["temperature"] = serialized(isnan(_temperature) ? "null" : String(_temperature, 2));
    obj["humidity"]    = serialized(isnan(_humidity)    ? "null" : String(_humidity, 1));
    obj["pressure"]    = serialized(isnan(_pressure)    ? "null" : String(_pressure, 1));
    obj["dewpoint"]    = serialized(isnan(_dewpoint)    ? "null" : String(_dewpoint, 2));
    obj["health"]      = healthToString(health());
    obj["total_reads"]  = _totalReads;
    obj["failed_reads"] = _failedReads;
}
