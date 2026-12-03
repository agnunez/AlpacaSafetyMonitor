#include "SafetyMonitorDevice.h"

// ---------------------------------------------------------------------------
SafetyMonitorDevice::SafetyMonitorDevice(SafetyEngine& engine, DomeController& dome)
    : AlpacaSafetyMonitor()
    , _engine(engine)
    , _dome(dome)
{
    strlcpy(_device_desc, "ASCOM Alpaca SafetyMonitor (weighted multi-sensor safety evaluation)", sizeof(_device_desc));
}

// ---------------------------------------------------------------------------
bool SafetyMonitorDevice::begin()
{
    return true;
}

// ---------------------------------------------------------------------------
// Remember the raw engine verdict (diagnostics). Automatic closing is done by the
// RoofSupervisor inside the roof task (level triggered), not here. The IsSafe value
// reported to Alpaca is the supervisor's effective safety (Unknown/stale => false).
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::updateSafetyState(bool safe)
{
    _issafe = safe;
}

// ---------------------------------------------------------------------------
// ASCOM Alpaca: GET /issafe
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::aGetIsSafe(AsyncWebServerRequest* request)
{
    _alpacaServer->respondBool(request, isConnected() && _dome.isSafeEffective());
}

void SafetyMonitorDevice::writeDeviceState(alpaca::StateList& list)
{
    list.addBool("IsSafe", _dome.isSafeEffective());
}

// ---------------------------------------------------------------------------
// JSON read -- only the generic Alpaca "General" block (name / description) is accepted.
// Safety thresholds, weights and delays are configured through /api/safety (config.json,
// validated); nothing safety related is read from settings.json or the Alpaca setup form.
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::aReadJson(JsonObject& root)
{
    AlpacaSafetyMonitor::aReadJson(root);
}

// ---------------------------------------------------------------------------
// JSON write -- serialize current config + state for the /setup web page
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::aWriteJson(JsonObject& root)
{
    AlpacaSafetyMonitor::aWriteJson(root);

    // State section -- read-only live values (keys prefixed with # are read-only by jsonFormer convention)
    JsonObject obj_state = root.createNestedObject(F("State"));
    obj_state[F("#Ambient_Temperature")]  = _engine.sensors().valueOrNan(sensorcore::Measurement::Temperature);
    obj_state[F("#Sky_Temperature")]      = _engine.sensors().valueOrNan(sensorcore::Measurement::SkyTemperature);
    obj_state[F("#Humidity")]             = _engine.sensors().valueOrNan(sensorcore::Measurement::Humidity);
    obj_state[F("#Pressure")]             = _engine.sensors().valueOrNan(sensorcore::Measurement::Pressure);
    obj_state[F("#Time_to_Open")]         = _engine.timeToOpen();
    obj_state[F("#Time_to_Close")]        = _engine.timeToClose();
    obj_state[F("#Safety_Monitor_Status")] = _dome.isSafeEffective();
    obj_state[F("#Safety_State")]         = SafetyEngine::stateToString(_engine.state());
}
