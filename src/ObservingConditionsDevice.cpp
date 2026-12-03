#include "ObservingConditionsDevice.h"

using namespace alpaca;
using sensorcore::Measurement;
using sensorcore::measurementInfo;

ObservingConditionsDevice::ObservingConditionsDevice(SensorManager& sensors)
    : AlpacaObservingConditions()
    , _sensors(sensors)
{
    strlcpy(_device_desc, "ASCOM Alpaca ObservingConditions (BME280 + MLX90614)", sizeof(_device_desc));
}

bool ObservingConditionsDevice::begin()
{
    return true;
}

void ObservingConditionsDevice::getValue(AsyncWebServerRequest* r, Measurement m)
{
    if (!_sensors.provides(m)) { notImplemented(r, measurementInfo(m).alpacaName); return; }
    float v; uint32_t age; const char* nm;
    if (!_sensors.read(m, v, age, nm) || !isFinite(v)) {
        _alpacaServer->respondError(r, ErrValueNotSet, "No valid reading available");
        return;
    }
    _alpacaServer->respondDouble(r, v);
}

void ObservingConditionsDevice::notImplemented(AsyncWebServerRequest* r, const char* what)
{
    std::string m = what;
    m += " is not implemented";
    _alpacaServer->respondError(r, ErrNotImplemented, m.c_str());
}

void ObservingConditionsDevice::aGetAveragePeriod(AsyncWebServerRequest* r)   { _alpacaServer->respondDouble(r, 0.0); }
void ObservingConditionsDevice::aGetDewPoint(AsyncWebServerRequest* r)        { getValue(r, Measurement::DewPoint); }
void ObservingConditionsDevice::aGetHumidity(AsyncWebServerRequest* r)        { getValue(r, Measurement::Humidity); }
void ObservingConditionsDevice::aGetPressure(AsyncWebServerRequest* r)        { getValue(r, Measurement::Pressure); }
void ObservingConditionsDevice::aGetSkyTemperature(AsyncWebServerRequest* r)  { getValue(r, Measurement::SkyTemperature); }
void ObservingConditionsDevice::aGetTemperature(AsyncWebServerRequest* r)     { getValue(r, Measurement::Temperature); }
void ObservingConditionsDevice::aGetCloudCover(AsyncWebServerRequest* r)      { getValue(r, Measurement::CloudCover); }
void ObservingConditionsDevice::aGetRainRate(AsyncWebServerRequest* r)        { getValue(r, Measurement::RainRate); }
void ObservingConditionsDevice::aGetSkyBrightness(AsyncWebServerRequest* r)   { getValue(r, Measurement::SkyBrightness); }
void ObservingConditionsDevice::aGetSkyQuality(AsyncWebServerRequest* r)      { getValue(r, Measurement::SkyQuality); }
void ObservingConditionsDevice::aGetStarFwhm(AsyncWebServerRequest* r)        { getValue(r, Measurement::StarFWHM); }
void ObservingConditionsDevice::aGetWindDirection(AsyncWebServerRequest* r)   { getValue(r, Measurement::WindDirection); }
void ObservingConditionsDevice::aGetWindGust(AsyncWebServerRequest* r)        { getValue(r, Measurement::WindGust); }
void ObservingConditionsDevice::aGetWindSpeed(AsyncWebServerRequest* r)       { getValue(r, Measurement::WindSpeed); }

void ObservingConditionsDevice::aGetSensorDescription(AsyncWebServerRequest* r)
{
    std::string name;
    if (!_alpacaServer->requireString(r, "SensorName", name)) return;
    Measurement m;
    if (!sensorcore::measurementFromProperty(name.c_str(), m)) { _alpacaServer->respondError(r, ErrInvalidValue, "Unknown SensorName"); return; }
    char d[96];
    if (!_sensors.provides(m) || !_sensors.sensorDescription(m, d, sizeof(d))) { notImplemented(r, name.c_str()); return; }
    _alpacaServer->respondString(r, d);
}

void ObservingConditionsDevice::aGetTimeSinceLastUpdate(AsyncWebServerRequest* r)
{
    std::string name;
    if (!_alpacaServer->requireString(r, "SensorName", name)) return;
    if (name.empty()) {                 // most recent update of any sensor
        // Mandatory member. ASCOM: return a negative value when no valid value has
        // ever been received (also the case when no sensor is detected at all).
        uint32_t best;
        _alpacaServer->respondDouble(r, _sensors.minAgeMs(best) ? best / 1000.0 : -1.0);
        return;
    }
    Measurement m;
    if (!sensorcore::measurementFromProperty(name.c_str(), m)) { _alpacaServer->respondError(r, ErrInvalidValue, "Unknown SensorName"); return; }
    if (!_sensors.provides(m)) { notImplemented(r, name.c_str()); return; }
    float v; uint32_t age; const char* nm;
    // No valid current reading -> negative value (ASCOM convention), not an error.
    _alpacaServer->respondDouble(r, _sensors.read(m, v, age, nm) ? age / 1000.0 : -1.0);
}

void ObservingConditionsDevice::aPutAveragePeriod(AsyncWebServerRequest* r)
{
    double v;
    if (!_alpacaServer->requireDouble(r, "AveragePeriod", v)) return;
    if (v != 0.0) { _alpacaServer->respondError(r, ErrInvalidValue, "Only an average period of 0 (instantaneous) is supported"); return; }
    _alpacaServer->respondOk(r);
}

void ObservingConditionsDevice::aPutRefresh(AsyncWebServerRequest* r)
{
    // Optional member; sensors are polled on their own schedule
    notImplemented(r, "Refresh");
}

void ObservingConditionsDevice::writeDeviceState(StateList& list)
{
    // Implemented properties only; NaN (no valid reading) is omitted by addDouble
    for (size_t i = 0; i < sensorcore::kMeasurementCount; i++) {
        const sensorcore::MeasurementInfo& e = sensorcore::kMeasurementTable[i];
        if (_sensors.provides(e.m)) list.addDouble(e.alpacaName, _sensors.valueOrNan(e.m));
    }
}

void ObservingConditionsDevice::aReadJson(JsonObject& root)
{
    AlpacaObservingConditions::aReadJson(root);
}

void ObservingConditionsDevice::aWriteJson(JsonObject& root)
{
    AlpacaObservingConditions::aWriteJson(root);

    // State section -- read-only live values (NaN -> null)
    JsonObject obj_state = root.createNestedObject(F("State"));
    auto put = [&](const char* key, float v) { if (isnan(v)) obj_state[key] = nullptr; else obj_state[key] = v; };
    put("#Ambient_Temperature", _sensors.valueOrNan(Measurement::Temperature));
    put("#Sky_Temperature",     _sensors.valueOrNan(Measurement::SkyTemperature));
    put("#Humidity",            _sensors.valueOrNan(Measurement::Humidity));
    put("#Pressure",            _sensors.valueOrNan(Measurement::Pressure));
    put("#Dewpoint",            _sensors.valueOrNan(Measurement::DewPoint));
    put("#Cloud_Cover",         _sensors.valueOrNan(Measurement::CloudCover));
    if (_sensors.provides(Measurement::SkyQuality))    put("#Sky_Quality",    _sensors.valueOrNan(Measurement::SkyQuality));
    if (_sensors.provides(Measurement::SkyBrightness)) put("#Sky_Brightness", _sensors.valueOrNan(Measurement::SkyBrightness));
    for (size_t i = 0; i < _sensors.sensorCount(); i++) {
        const SensorBase* s = _sensors.sensorAt(i);
        obj_state[String("#") + s->name() + "_Status"] = healthToString(s->health());
    }
}
