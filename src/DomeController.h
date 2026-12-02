#pragma once
#include <Arduino.h>
#include <functional>
#include <memory>
#include "SettingsManager.h"
#include "SafetyEngine.h"
#include "RoofStateMachine.h"
#include "ArduinoRoofIO.h"

// Thin Arduino wrapper around the pure RoofStateMachine: builds RoofParams from settings
// (a copy), instantiates the configured driver + IO, forwards commands and persists state.
class DomeController {
public:
    DomeController(SettingsManager& settings, SafetyEngine& safety);

    bool begin();
    void update(uint32_t now_ms);

    // Commands (only set pending state in the state machine; applied by update())
    DomeCommandResult openShutter();
    DomeCommandResult closeShutter();
    DomeCommandResult abortSlew();
    DomeCommandResult clearError();

    // Read-only state accessors
    ShutterStatus shutterStatus() const { return _sm ? _sm->status() : ShutterStatus::Error; }
    bool endstopOpen() const   { return _sm && _sm->endstopOpen(); }
    bool endstopClosed() const { return _sm && _sm->endstopClosed(); }
    bool safetyOverride() const;          // RAM only, expires automatically
    void setSafetyOverride(bool v);
    const char* lastReason() const { return _sm ? _sm->lastReason() : "not started"; }
    const char* driverName() const { return _driver ? _driver->name() : "none"; }
    DriverType runningDriverType() const { return _runningType; }
    DriverFault driverFault() const { return _driver ? _driver->fault() : DriverFault::Unconfigured; }
    bool isMoving() const { return _sm && _sm->isMoving(); }

    const char* uniqueId() const { return _settings.dome().unique_id; }

    // Hot-reload of timing parameters (driver type / pins need a reboot)
    void reloadTimeoutsFromSettings();

    // Notify owner of every status transition
    using StateChangeCallback = std::function<void(ShutterStatus newState, const char* reason)>;
    void setStateChangeCallback(StateChangeCallback cb) { _onChange = cb; }

private:
    SettingsManager& _settings;
    SafetyEngine&    _safety;
    StateChangeCallback _onChange;

    DriverType _runningType = DriverType::None;
    std::unique_ptr<IRoofDriver>       _driver;
    std::unique_ptr<ArduinoRoofIO>     _io;
    std::unique_ptr<RoofStateMachine>  _sm;

    RoofParams _buildParams() const;
};
