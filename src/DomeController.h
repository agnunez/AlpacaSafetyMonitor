#pragma once
#include <Arduino.h>
#include <atomic>
#include <memory>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "SettingsManager.h"
#include "SafetyEngine.h"
#include "RoofStateMachine.h"
#include "RoofSupervisor.h"
#include "RoofSnapshot.h"
#include "ArduinoRoofIO.h"

// Small POD event from the roof task to loop() (logging, NVS persistence, MQTT).
struct RoofEvent {
    enum Type : uint8_t { StateChange, Persist, AlarmRaised, AlarmCleared };
    uint8_t type;
    uint8_t status;       // ShutterStatus
    char    text[48];     // reason / alarm text
};

// Owns the roof hardware and runs state machine + supervisor in a dedicated FreeRTOS task
// (core 1, priority 3, 10 ms period, task watchdog subscribed).
//
// Thread model:
//  - roof task: the ONLY user of RoofStateMachine / driver / supervisor after begin().
//    No I2C, network, NVS writes, MQTT or Serial inside it.
//  - any other task (AsyncTCP handlers, loop): snapshot() + queue API below. Handlers get an
//    immediate DomeCommandResult from a pre-check against the snapshot; the real command is
//    queued (STOP/abort bypasses the queue via an atomic flag).
//  - loop(): drains events with popEvent() and does logging / NVS / MQTT.
class DomeController {
public:
    DomeController(SettingsManager& settings, SafetyEngine& safety);

    // Loads dome NVS, builds driver + IO (outputs go to idle level), derives boot state and
    // starts the roof task. Call early in setup(). Returns true if a driver is configured.
    bool begin();

    // ---- commands (callable from any task) ----
    DomeCommandResult openShutter();
    DomeCommandResult closeShutter();
    DomeCommandResult abortSlew();      // bypasses the queue
    DomeCommandResult clearError();
    bool setSafetyOverride(bool v);     // false = queue full

    // ---- state (copied from the published snapshot) ----
    RoofSnapshot snapshot() const;
    ShutterStatus shutterStatus() const { return snapshot().status; }
    bool endstopOpen() const   { return snapshot().endstopOpen; }
    bool endstopClosed() const { return snapshot().endstopClosed; }
    bool safetyOverride() const { return snapshot().overrideActive; }
    bool isMoving() const { return snapshot().moving; }
    bool isSafeEffective() const { return snapshot().eff == EffSafety::Safe; }
    const char* driverName() const { return _driver ? _driver->name() : "none"; }
    DriverType runningDriverType() const { return _runningType; }
    const char* uniqueId() const { return _settings.dome().unique_id; }

    // Timing/supervisor parameters changed in settings: copied and applied by the roof task
    // when the roof is idle. Pin / driver changes still need a reboot.
    void reloadTimeoutsFromSettings();

    // loop(): pop one pending event (false if none)
    bool popEvent(RoofEvent& ev);

    static const char* causeName(ErrorCause c);

private:
    SettingsManager& _settings;
    SafetyEngine&    _safety;

    DriverType _runningType = DriverType::None;
    std::unique_ptr<IRoofDriver>       _driver;
    std::unique_ptr<ArduinoRoofIO>     _io;
    std::unique_ptr<RoofStateMachine>  _sm;
    RoofSupervisor                     _sup;

    QueueHandle_t _cmdQ = nullptr;
    QueueHandle_t _evtQ = nullptr;
    TaskHandle_t  _task = nullptr;
    std::atomic<bool> _abortFlag{false};

    // snapshot (spinlock protected copy)
    mutable portMUX_TYPE _snapMux = portMUX_INITIALIZER_UNLOCKED;
    RoofSnapshot _snap;

    // parameter hand-over (copy + dirty flag; applied by the roof task when idle)
    portMUX_TYPE _parMux = portMUX_INITIALIZER_UNLOCKED;
    RoofParams   _parNew;
    std::atomic<bool> _parDirty{false};

    // roof-task-only state
    EffSafety _eff = EffSafety::Unknown;     // read by the state machine's isSafe callback
    uint32_t  _bootMs = 0;
    uint32_t  _lastSafetyAge = 0;

    RoofParams _buildParams() const;
    void pushEvent(uint8_t type, uint8_t status, const char* text);
    DomeCommandResult enqueue(RoofCmdType t, bool arg, DomeCommandResult okResult);

    static void taskTrampoline(void* arg);
    void taskLoop();
    void tick(uint32_t now);
    void processCommands(uint32_t now);
    void publish(uint32_t now);
};
