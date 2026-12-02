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
    _alpacaServer->respondBool(request, _dome.isSafeEffective());
}

void SafetyMonitorDevice::writeDeviceState(alpaca::StateList& list)
{
    list.addBool("IsSafe", _dome.isSafeEffective());
}

// ---------------------------------------------------------------------------
// JSON read -- deserialize config from web UI (jsonFormer compatible)
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::aReadJson(JsonObject& root)
{
    AlpacaSafetyMonitor::aReadJson(root);

    // Configuration section -- safety thresholds and delays
    if (JsonObject obj_config = root[F("Configuration")]) {
        SafetyConfig& cfg = _engine._settings.safety();

        cfg.temperature.arm_value    = obj_config[F("Temp_Arm")]       | cfg.temperature.arm_value;
        cfg.temperature.disarm_value = obj_config[F("Temp_Disarm")]    | cfg.temperature.disarm_value;
        cfg.temperature.weight       = obj_config[F("Temp_Weight")]    | cfg.temperature.weight;
        cfg.temperature.enabled      = obj_config[F("Temp_Enabled")]   | cfg.temperature.enabled;

        cfg.sky_temp.arm_value    = obj_config[F("Sky_Arm")]       | cfg.sky_temp.arm_value;
        cfg.sky_temp.disarm_value = obj_config[F("Sky_Disarm")]    | cfg.sky_temp.disarm_value;
        cfg.sky_temp.weight       = obj_config[F("Sky_Weight")]    | cfg.sky_temp.weight;
        cfg.sky_temp.enabled      = obj_config[F("Sky_Enabled")]   | cfg.sky_temp.enabled;

        cfg.humidity.arm_value    = obj_config[F("Humid_Arm")]     | cfg.humidity.arm_value;
        cfg.humidity.disarm_value = obj_config[F("Humid_Disarm")]  | cfg.humidity.disarm_value;
        cfg.humidity.weight       = obj_config[F("Humid_Weight")]  | cfg.humidity.weight;
        cfg.humidity.enabled      = obj_config[F("Humid_Enabled")] | cfg.humidity.enabled;

        cfg.dew_margin.arm_value    = obj_config[F("Dew_Arm")]     | cfg.dew_margin.arm_value;
        cfg.dew_margin.disarm_value = obj_config[F("Dew_Disarm")]  | cfg.dew_margin.disarm_value;
        cfg.dew_margin.weight       = obj_config[F("Dew_Weight")]  | cfg.dew_margin.weight;
        cfg.dew_margin.enabled      = obj_config[F("Dew_Enabled")] | cfg.dew_margin.enabled;

        cfg.delay_to_open_s  = obj_config[F("Delay_to_Open")]  | cfg.delay_to_open_s;
        cfg.delay_to_close_s = obj_config[F("Delay_to_Close")] | cfg.delay_to_close_s;
        cfg.trend_window_s   = obj_config[F("Trend_Window")]   | cfg.trend_window_s;
        cfg.trend_threshold  = obj_config[F("Trend_Threshold")]| cfg.trend_threshold;
    }

    // NOTE: IsSafe is read-only and is never restored from JSON.
}

// ---------------------------------------------------------------------------
// JSON write -- serialize current config + state for the /setup web page
// ---------------------------------------------------------------------------
void SafetyMonitorDevice::aWriteJson(JsonObject& root)
{
    AlpacaSafetyMonitor::aWriteJson(root);

    const SafetyConfig& cfg = _engine._settings.safety();

    // Configuration section
    JsonObject obj_config = root.createNestedObject(F("Configuration"));

    obj_config[F("Temp_Arm")]       = cfg.temperature.arm_value;
    obj_config[F("Temp_Disarm")]    = cfg.temperature.disarm_value;
    obj_config[F("Temp_Weight")]    = cfg.temperature.weight;
    obj_config[F("Temp_Enabled")]   = cfg.temperature.enabled;

    obj_config[F("Sky_Arm")]        = cfg.sky_temp.arm_value;
    obj_config[F("Sky_Disarm")]     = cfg.sky_temp.disarm_value;
    obj_config[F("Sky_Weight")]     = cfg.sky_temp.weight;
    obj_config[F("Sky_Enabled")]    = cfg.sky_temp.enabled;

    obj_config[F("Humid_Arm")]      = cfg.humidity.arm_value;
    obj_config[F("Humid_Disarm")]   = cfg.humidity.disarm_value;
    obj_config[F("Humid_Weight")]   = cfg.humidity.weight;
    obj_config[F("Humid_Enabled")]  = cfg.humidity.enabled;

    obj_config[F("Dew_Arm")]        = cfg.dew_margin.arm_value;
    obj_config[F("Dew_Disarm")]     = cfg.dew_margin.disarm_value;
    obj_config[F("Dew_Weight")]     = cfg.dew_margin.weight;
    obj_config[F("Dew_Enabled")]    = cfg.dew_margin.enabled;

    obj_config[F("Delay_to_Open")]  = cfg.delay_to_open_s;
    obj_config[F("Delay_to_Close")] = cfg.delay_to_close_s;
    obj_config[F("Trend_Window")]   = cfg.trend_window_s;
    obj_config[F("Trend_Threshold")]= cfg.trend_threshold;

    // State section -- read-only live values (keys prefixed with # are read-only by jsonFormer convention)
    JsonObject obj_state = root.createNestedObject(F("State"));
    obj_state[F("#Ambient_Temperature")]  = _engine._sensors.valueOrNan(sensorcore::Measurement::Temperature);
    obj_state[F("#Sky_Temperature")]      = _engine._sensors.valueOrNan(sensorcore::Measurement::SkyTemperature);
    obj_state[F("#Humidity")]             = _engine._sensors.valueOrNan(sensorcore::Measurement::Humidity);
    obj_state[F("#Pressure")]             = _engine._sensors.valueOrNan(sensorcore::Measurement::Pressure);
    obj_state[F("#Time_to_Open")]         = _engine.timeToOpen();
    obj_state[F("#Time_to_Close")]        = _engine.timeToClose();
    obj_state[F("#Safety_Monitor_Status")] = _dome.isSafeEffective();
    obj_state[F("#Safety_State")]         = SafetyEngine::stateToString(_engine.state());
}
