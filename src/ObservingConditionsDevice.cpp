#include "ObservingConditionsDevice.h"

using namespace alpaca;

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

ObservingConditionsDevice::Prop ObservingConditionsDevice::propFromName(const char* n)
{
    if (iequals(n, "Temperature"))    return P_Temperature;
    if (iequals(n, "Humidity"))       return P_Humidity;
    if (iequals(n, "Pressure"))       return P_Pressure;
    if (iequals(n, "DewPoint"))       return P_DewPoint;
    if (iequals(n, "SkyTemperature")) return P_SkyTemperature;
    if (iequals(n, "CloudCover"))     return P_CloudCover;
    static const char* const unimpl[] = { "RainRate", "SkyBrightness", "SkyQuality", "StarFWHM",
                                          "WindDirection", "WindGust", "WindSpeed" };
    for (size_t i = 0; i < sizeof(unimpl) / sizeof(unimpl[0]); i++)
        if (iequals(n, unimpl[i])) return P_Unimplemented;
    return P_Unknown;
}

ISensor* ObservingConditionsDevice::sensorFor(Prop p) const
{
    switch (p) {
        case P_Temperature: case P_Humidity: case P_Pressure: case P_DewPoint:
            return _sensors.bme280();
        case P_SkyTemperature: case P_CloudCover:
            return _sensors.mlx90614();
        default:
            return nullptr;
    }
}

float ObservingConditionsDevice::rawValue(Prop p) const
{
    ISensor* s = sensorFor(p);
    if (!s || !s->hasValidData()) return NAN;
    switch (p) {
        case P_Temperature:    return _sensors.temperature();
        case P_Humidity:       return _sensors.humidity();
        case P_Pressure:       return _sensors.pressure();
        case P_DewPoint:       return _sensors.dewpoint();
        case P_SkyTemperature: return _sensors.skyTemperature();
        case P_CloudCover:     return _sensors.cloudCover();
        default:               return NAN;
    }
}

bool ObservingConditionsDevice::value(AsyncWebServerRequest* r, Prop p, double& out)
{
    float v = rawValue(p);
    if (!isFinite(v)) {
        _alpacaServer->respondError(r, ErrValueNotSet, "No valid reading available");
        return false;
    }
    out = v;
    return true;
}

void ObservingConditionsDevice::getValue(AsyncWebServerRequest* r, Prop p)
{
    double v;
    if (value(r, p, v)) _alpacaServer->respondDouble(r, v);
}

void ObservingConditionsDevice::notImplemented(AsyncWebServerRequest* r, const char* what)
{
    std::string m = what;
    m += " is not implemented";
    _alpacaServer->respondError(r, ErrNotImplemented, m.c_str());
}

void ObservingConditionsDevice::aGetAveragePeriod(AsyncWebServerRequest* r)   { _alpacaServer->respondDouble(r, 0.0); }
void ObservingConditionsDevice::aGetDewPoint(AsyncWebServerRequest* r)        { getValue(r, P_DewPoint); }
void ObservingConditionsDevice::aGetHumidity(AsyncWebServerRequest* r)        { getValue(r, P_Humidity); }
void ObservingConditionsDevice::aGetPressure(AsyncWebServerRequest* r)        { getValue(r, P_Pressure); }
void ObservingConditionsDevice::aGetSkyTemperature(AsyncWebServerRequest* r)  { getValue(r, P_SkyTemperature); }
void ObservingConditionsDevice::aGetTemperature(AsyncWebServerRequest* r)     { getValue(r, P_Temperature); }
void ObservingConditionsDevice::aGetCloudCover(AsyncWebServerRequest* r)      { getValue(r, P_CloudCover); }
void ObservingConditionsDevice::aGetRainRate(AsyncWebServerRequest* r)        { notImplemented(r, "RainRate"); }
void ObservingConditionsDevice::aGetSkyBrightness(AsyncWebServerRequest* r)   { notImplemented(r, "SkyBrightness"); }
void ObservingConditionsDevice::aGetSkyQuality(AsyncWebServerRequest* r)      { notImplemented(r, "SkyQuality"); }
void ObservingConditionsDevice::aGetStarFwhm(AsyncWebServerRequest* r)        { notImplemented(r, "StarFWHM"); }
void ObservingConditionsDevice::aGetWindDirection(AsyncWebServerRequest* r)   { notImplemented(r, "WindDirection"); }
void ObservingConditionsDevice::aGetWindGust(AsyncWebServerRequest* r)        { notImplemented(r, "WindGust"); }
void ObservingConditionsDevice::aGetWindSpeed(AsyncWebServerRequest* r)       { notImplemented(r, "WindSpeed"); }

void ObservingConditionsDevice::aGetSensorDescription(AsyncWebServerRequest* r)
{
    std::string name;
    if (!_alpacaServer->requireString(r, "SensorName", name)) return;
    Prop p = propFromName(name.c_str());
    if (p == P_Unknown) { _alpacaServer->respondError(r, ErrInvalidValue, "Unknown SensorName"); return; }
    if (p == P_Unimplemented) { notImplemented(r, name.c_str()); return; }
    ISensor* s = sensorFor(p);
    std::string d = (p == P_SkyTemperature || p == P_CloudCover) ? "MLX90614" : "BME280";
    if (s) { d += " sensor, health "; d += healthToString(s->health()); }
    else   d += " sensor (not present)";
    _alpacaServer->respondString(r, d.c_str());
}

void ObservingConditionsDevice::aGetTimeSinceLastUpdate(AsyncWebServerRequest* r)
{
    std::string name;
    if (!_alpacaServer->requireString(r, "SensorName", name)) return;
    uint32_t now = millis();
    if (name.empty()) {                 // most recent update of any sensor
        ISensor* list[2] = { _sensors.bme280(), _sensors.mlx90614() };
        bool any = false;
        uint32_t best = 0;
        for (int i = 0; i < 2; i++) {
            if (list[i] && list[i]->hasValidData()) {
                uint32_t age = now - list[i]->lastSuccessMs();
                if (!any || age < best) { best = age; any = true; }
            }
        }
        if (!any) { _alpacaServer->respondError(r, ErrValueNotSet, "No valid reading available"); return; }
        _alpacaServer->respondDouble(r, best / 1000.0);
        return;
    }
    Prop p = propFromName(name.c_str());
    if (p == P_Unknown) { _alpacaServer->respondError(r, ErrInvalidValue, "Unknown SensorName"); return; }
    if (p == P_Unimplemented) { notImplemented(r, name.c_str()); return; }
    ISensor* s = sensorFor(p);
    if (!s || !s->hasValidData()) { _alpacaServer->respondError(r, ErrValueNotSet, "No valid reading available"); return; }
    _alpacaServer->respondDouble(r, (uint32_t)(now - s->lastSuccessMs()) / 1000.0);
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
    static const struct { const char* n; Prop p; } props[] = {
        {"CloudCover", P_CloudCover}, {"DewPoint", P_DewPoint}, {"Humidity", P_Humidity},
        {"Pressure", P_Pressure}, {"SkyTemperature", P_SkyTemperature}, {"Temperature", P_Temperature}
    };
    for (size_t i = 0; i < sizeof(props) / sizeof(props[0]); i++)
        list.addDouble(props[i].n, rawValue(props[i].p));    // NaN omitted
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
    put("#Ambient_Temperature", _sensors.temperature());
    put("#Sky_Temperature",     _sensors.skyTemperature());
    put("#Humidity",            _sensors.humidity());
    put("#Pressure",            _sensors.pressure());
    put("#Dewpoint",            _sensors.dewpoint());
    put("#Cloud_Cover",         _sensors.cloudCover());
    obj_state[F("#BME280_Status")]   = _sensors.bme280()   ? healthToString(_sensors.bme280()->health())   : "N/A";
    obj_state[F("#MLX90614_Status")] = _sensors.mlx90614() ? healthToString(_sensors.mlx90614()->health()) : "N/A";
}
