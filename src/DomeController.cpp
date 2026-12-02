#include "DomeController.h"
#include "HBridgeDriver.h"
#include "GateLevelDriver.h"
#include "NullRoofDriver.h"

static const char* statusName(ShutterStatus s)
{
    switch (s) {
        case ShutterStatus::Open:    return "Open";
        case ShutterStatus::Closed:  return "Closed";
        case ShutterStatus::Opening: return "Opening";
        case ShutterStatus::Closing: return "Closing";
        default:                     return "Error";
    }
}

DomeController::DomeController(SettingsManager& settings, SafetyEngine& safety)
    : _settings(settings)
    , _safety(safety)
{
}

RoofParams DomeController::_buildParams() const
{
    const DomeConfig& c = _settings.dome();
    RoofParams p;
    p.driver_type          = _runningType;
    p.move_timeout_ms      = c.move_timeout_ms;
    p.reversal_ms          = c.reversal_ms;
    p.debounce_ms          = c.debounce_ms;
    p.retry_pause_ms       = c.retry_pause_ms;
    p.prewarn_ms           = c.prewarn_ms;
    p.min_travel_ms        = c.min_travel_ms;
    p.endstop_release_ms   = c.endstop_release_ms;
    p.override_expiry_ms   = c.override_expiry_s * 1000UL;
    p.button_open_enabled  = c.button_open_pin  >= 0;
    p.button_close_enabled = c.button_close_pin >= 0;
    p.button_stop_enabled  = c.button_stop_pin  >= 0;
    return p;
}

bool DomeController::begin()
{
    // Load cached settings & generate UID if needed (also creates NVS namespace)
    _settings.loadDomeFromNVS();
    const DomeConfig& cfg = _settings.dome();

    _runningType = (cfg.driver_type == 1) ? DriverType::HBridge
                 : (cfg.driver_type == 2) ? DriverType::GateLevel
                                          : DriverType::None;

    // 1) driver first: outputs go to their safe level before anything else
    if (_runningType == DriverType::HBridge) {
        HBridgeConfig hb;
        hb.rpwm_pin = cfg.hb_rpwm_pin;
        hb.lpwm_pin = cfg.hb_lpwm_pin;
        hb.en_pin = cfg.hb_en_pin;
        hb.is_r_pin = cfg.hb_is_r_pin;
        hb.is_l_pin = cfg.hb_is_l_pin;
        hb.pwm_freq = cfg.hb_pwm_freq;
        hb.ramp_ms = cfg.hb_ramp_ms;
        hb.max_duty_pct = cfg.hb_max_duty_pct;
        hb.overcurrent_raw = cfg.hb_overcurrent_raw;
        hb.blanking_ms = cfg.hb_blanking_ms;
        _driver.reset(new HBridgeDriver(hb));
    } else if (_runningType == DriverType::GateLevel) {
        _driver.reset(new GateLevelDriver(cfg.gate_pin, cfg.gate_active_low));
    } else {
        _driver.reset(new NullRoofDriver());
    }
    if (_runningType != DriverType::None) _driver->begin();

    // 2) IO (pins untouched when the roof is unconfigured)
    RoofIOConfig io;
    io.endstop_open_pin   = cfg.endstop_open_pin;
    io.endstop_close_pin  = cfg.endstop_close_pin;
    io.endstop_active_low = cfg.endstop_active_low;
    io.button_open_pin    = cfg.button_open_pin;
    io.button_close_pin   = cfg.button_close_pin;
    io.button_stop_pin    = cfg.button_stop_pin;
    io.beacon_pin         = cfg.beacon_pin;
    io.beacon_active_high = cfg.beacon_active_high;
    if (_runningType == DriverType::None) {
        io = RoofIOConfig();   // all -1
    }
    _io.reset(new ArduinoRoofIO(io));
    if (_runningType != DriverType::None) _io->begin();

    // 3) state machine
    _sm.reset(new RoofStateMachine(*_driver, *_io, _buildParams()));
    _sm->setIsSafe([this]() { return _safety.isSafe(); });
    _sm->setOnPersist([this](ShutterStatus s) {
        if (_settings.dome().last_state != (uint8_t)s) _settings.saveDomeStateToNVS((uint8_t)s);
    });
    _sm->setOnChange([this](ShutterStatus s, const char* reason) {
        Serial.printf("# DomeController: state -> %d (%s) [%s]\n", (int)s, statusName(s), reason ? reason : "");
        if (_onChange) _onChange(s, reason);
    });
    _sm->setBootHint(cfg.last_state);
    _sm->begin(millis());

    Serial.printf("# DomeController: driver=%s, boot state = %d (%s) [%s], previous hint=%d, uid=%s\n",
                  _driver->name(), (int)_sm->status(), statusName(_sm->status()),
                  _sm->lastReason(), (int)cfg.last_state, cfg.unique_id);
    return _runningType != DriverType::None;
}

void DomeController::reloadTimeoutsFromSettings()
{
    if (_sm) _sm->setParams(_buildParams());
}

void DomeController::update(uint32_t now_ms)
{
    if (!_sm) return;
    _driver->update(now_ms);
    _sm->update(now_ms);
}

DomeCommandResult DomeController::openShutter()
{
    return _sm ? _sm->open(millis()) : DomeCommandResult::HardwareNotConfigured;
}

DomeCommandResult DomeController::closeShutter()
{
    return _sm ? _sm->close(millis()) : DomeCommandResult::HardwareNotConfigured;
}

DomeCommandResult DomeController::abortSlew()
{
    return _sm ? _sm->abort() : DomeCommandResult::HardwareNotConfigured;
}

DomeCommandResult DomeController::clearError()
{
    return _sm ? _sm->clearError() : DomeCommandResult::HardwareNotConfigured;
}

bool DomeController::safetyOverride() const
{
    return _sm && _sm->overrideActive(millis());
}

void DomeController::setSafetyOverride(bool v)
{
    if (_sm) _sm->setOverride(v, millis());
}
