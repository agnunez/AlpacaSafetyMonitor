#include "DomeController.h"
#include "HBridgeDriver.h"
#include "GateLevelDriver.h"
#include "NullRoofDriver.h"
#include <esp_task_wdt.h>

// Roof task parameters
static const uint8_t  ROOF_TASK_CORE      = 1;
static const UBaseType_t ROOF_TASK_PRIO   = 3;      // loopTask runs at 1
static const uint32_t ROOF_TASK_STACK     = 6144;   // bytes
static const uint32_t ROOF_TASK_PERIOD_MS = 10;
static const uint32_t ROOF_WDT_TIMEOUT_S  = 5;
static const int      CMD_QUEUE_DEPTH     = 8;
static const int      EVT_QUEUE_DEPTH     = 24;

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

const char* DomeController::causeName(ErrorCause c)
{
    switch (c) {
        case ErrorCause::Timeout:      return "timeout";
        case ErrorCause::DriverFault:  return "driver_fault";
        case ErrorCause::BothEndstops: return "both_endstops";
        case ErrorCause::Plausibility: return "plausibility";
        case ErrorCause::StopPressed:  return "stop_pressed";
        case ErrorCause::Unknown:      return "position_unknown";
        case ErrorCause::Aborted:      return "aborted";
        case ErrorCause::Unconfigured: return "unconfigured";
        default:                       return "none";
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
    p.stale_safety_ms         = c.stale_safety_ms;
    p.boot_grace_ms           = c.boot_grace_ms;
    p.supervisor_backoff_ms   = c.supervisor_backoff_ms;
    p.supervisor_max_attempts = c.supervisor_max_attempts;
    p.button_open_enabled  = c.button_open_pin  >= 0;
    p.button_close_enabled = c.button_close_pin >= 0;
    p.button_stop_enabled  = c.button_stop_pin  >= 0;
    return p;
}

bool DomeController::begin()
{
    _cmdQ = xQueueCreate(CMD_QUEUE_DEPTH, sizeof(RoofCmd));
    _evtQ = xQueueCreate(EVT_QUEUE_DEPTH, sizeof(RoofEvent));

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

    // 3) state machine + supervisor (callbacks only enqueue small POD events)
    RoofParams params = _buildParams();
    _sm.reset(new RoofStateMachine(*_driver, *_io, params));
    _sm->setIsSafe([this]() { return _eff == EffSafety::Safe; });
    _sm->setOnPersist([this](ShutterStatus s) { pushEvent(RoofEvent::Persist, (uint8_t)s, ""); });
    _sm->setOnChange([this](ShutterStatus s, const char* reason) {
        pushEvent(RoofEvent::StateChange, (uint8_t)s, reason ? reason : "");
    });
    _sm->setBootHint(cfg.last_state);
    _bootMs = millis();
    _sup.setParams(params);
    _sup.begin(_bootMs);
    _sm->begin(_bootMs);
    publish(_bootMs);

    Serial.printf("# DomeController: driver=%s, boot state = %d (%s) [%s], previous hint=%d, uid=%s\n",
                  _driver->name(), (int)_sm->status(), statusName(_sm->status()),
                  _sm->lastReason(), (int)cfg.last_state, cfg.unique_id);

    // 4) task watchdog: IDF 4.4 has ONE global TWDT timeout. Arduino already initialises it
    //    (5 s, panic); re-assert that explicitly, then subscribe the roof task (in taskLoop).
    //    loopTask is deliberately NOT subscribed: loop() may legitimately block for seconds
    //    (MQTT connect, I2C recovery) and the supervisor already closes the roof if the safety
    //    verdict goes stale because loop() stopped running.
    esp_err_t wdt = esp_task_wdt_init(ROOF_WDT_TIMEOUT_S, true);
    Serial.printf("# DomeController: TWDT init %ds panic -> %s\n", (int)ROOF_WDT_TIMEOUT_S,
                  wdt == ESP_OK ? "ok" : esp_err_to_name(wdt));

    BaseType_t ok = xTaskCreatePinnedToCore(taskTrampoline, "roof", ROOF_TASK_STACK, this,
                                            ROOF_TASK_PRIO, &_task, ROOF_TASK_CORE);
    if (ok != pdPASS) Serial.println(F("# DomeController: ERROR - roof task creation failed"));
    return _runningType != DriverType::None;
}

// ---------------------------------------------------------------------------
// Roof task
// ---------------------------------------------------------------------------
void DomeController::taskTrampoline(void* arg)
{
    static_cast<DomeController*>(arg)->taskLoop();
}

void DomeController::taskLoop()
{
    esp_task_wdt_add(nullptr);
    TickType_t last = xTaskGetTickCount();
    for (;;) {
        esp_task_wdt_reset();
        tick((uint32_t)millis());
        vTaskDelayUntil(&last, pdMS_TO_TICKS(ROOF_TASK_PERIOD_MS));
    }
}

void DomeController::processCommands(uint32_t now)
{
    RoofCmd c;
    for (int i = 0; i < CMD_QUEUE_DEPTH && xQueueReceive(_cmdQ, &c, 0) == pdTRUE; i++) {
        switch (c.type) {
            case RoofCmdType::Open:
                _sm->open(now);
                break;
            case RoofCmdType::Close:
                if (_sm->close(now) == DomeCommandResult::Accepted) _sup.manualRecovery();
                break;
            case RoofCmdType::Abort:
                _sm->abort();
                break;
            case RoofCmdType::ClearError:
                if (_sm->clearError() == DomeCommandResult::Accepted) _sup.manualRecovery();
                break;
            case RoofCmdType::SetOverride:
                _sm->setOverride(c.arg, now);
                break;
        }
    }
}

void DomeController::tick(uint32_t now)
{
    // 1) STOP/abort has priority and never goes through the queue
    if (_abortFlag.exchange(false)) _sm->abort();

    // 2) queued commands
    processCommands(now);

    // 3) new parameters, only while idle
    if (_parDirty.load() && !_sm->isMoving()) {
        RoofParams p;
        portENTER_CRITICAL(&_parMux);
        p = _parNew;
        _parDirty.store(false);
        portEXIT_CRITICAL(&_parMux);
        _sm->setParams(p);
        _sup.setParams(p);
    }

    // 4) supervisor (also computes the effective safety used by the state machine)
    SafetySnapshot ss = _safety.snapshot();
    SupervisorInput in;
    in.now = now;
    in.verdict = (ss.verdict == SafetyVerdict::Safe)   ? SafetyIn::Safe
               : (ss.verdict == SafetyVerdict::Unsafe) ? SafetyIn::Unsafe : SafetyIn::Unknown;
    in.verdictUpdatedMs = ss.updatedMs;
    in.status = _sm->status();
    in.cause = _sm->errorCause();
    in.fault = _driver->fault();
    in.overrideActive = _sm->overrideActive(now);
    SupervisorOutput o = _sup.evaluate(in);
    _eff = o.eff;
    if (o.requestClose) _sm->close(now);       // result ignored: level triggered, retried by rules
    _sm->setAlarmBeacon(o.alarm);
    if (o.alarmRaised)  pushEvent(RoofEvent::AlarmRaised, (uint8_t)in.status, _sup.alarmReason());
    if (o.alarmCleared) pushEvent(RoofEvent::AlarmCleared, (uint8_t)in.status, "ALARM cleared");

    // 5) drive hardware
    _driver->update(now);
    _sm->update(now);

    // 6) publish status snapshot
    publish(now);
    _lastSafetyAge = o.safetyAgeMs;
}

void DomeController::publish(uint32_t now)
{
    RoofSnapshot s;
    s.valid = true;
    s.driverType = _runningType;
    s.status = _sm->status();
    s.endstopOpen = _sm->endstopOpen();
    s.endstopClosed = _sm->endstopClosed();
    s.moving = _sm->isMoving();
    s.stopHeld = _sm->params().button_stop_enabled && _sm->stopHeld();
    s.overrideActive = _sm->overrideActive(now);
    s.canStop = _driver->canStopMidTravel();
    s.fault = _driver->fault();
    s.cause = _sm->errorCause();
    s.eff = _eff;
    s.safetyAgeMs = _lastSafetyAge;
    s.alarm = _sup.alarm();
    strlcpy(s.reason, _sm->lastReason(), sizeof(s.reason));
    strlcpy(s.alarmReason, _sup.alarmReason(), sizeof(s.alarmReason));

    portENTER_CRITICAL(&_snapMux);
    _snap = s;
    portEXIT_CRITICAL(&_snapMux);
}

void DomeController::pushEvent(uint8_t type, uint8_t status, const char* text)
{
    if (!_evtQ) return;
    RoofEvent ev;
    ev.type = type;
    ev.status = status;
    strlcpy(ev.text, text ? text : "", sizeof(ev.text));
    xQueueSend(_evtQ, &ev, 0);     // never block the roof task; a dropped log event is harmless
}

bool DomeController::popEvent(RoofEvent& ev)
{
    return _evtQ && xQueueReceive(_evtQ, &ev, 0) == pdTRUE;
}

RoofSnapshot DomeController::snapshot() const
{
    RoofSnapshot s;
    portENTER_CRITICAL(&_snapMux);
    s = _snap;
    portEXIT_CRITICAL(&_snapMux);
    return s;
}

// ---------------------------------------------------------------------------
// Command API (called from AsyncTCP / loop tasks)
// ---------------------------------------------------------------------------
DomeCommandResult DomeController::enqueue(RoofCmdType t, bool arg, DomeCommandResult okResult)
{
    RoofCmd c;
    c.type = t;
    c.arg = arg;
    if (!_cmdQ || xQueueSend(_cmdQ, &c, 0) != pdTRUE) return DomeCommandResult::Busy;
    return okResult;
}

DomeCommandResult DomeController::openShutter()
{
    DomeCommandResult r = RoofPrecheck::open(snapshot());
    return (r == DomeCommandResult::Accepted) ? enqueue(RoofCmdType::Open, false, r) : r;
}

DomeCommandResult DomeController::closeShutter()
{
    DomeCommandResult r = RoofPrecheck::close(snapshot());
    return (r == DomeCommandResult::Accepted) ? enqueue(RoofCmdType::Close, false, r) : r;
}

DomeCommandResult DomeController::abortSlew()
{
    DomeCommandResult r = RoofPrecheck::abort(snapshot());
    if (r == DomeCommandResult::Accepted) _abortFlag.store(true);
    return r;
}

DomeCommandResult DomeController::clearError()
{
    DomeCommandResult r = RoofPrecheck::clearError(snapshot());
    return (r == DomeCommandResult::Accepted) ? enqueue(RoofCmdType::ClearError, false, r) : r;
}

bool DomeController::setSafetyOverride(bool v)
{
    return enqueue(RoofCmdType::SetOverride, v, DomeCommandResult::Accepted) == DomeCommandResult::Accepted;
}

void DomeController::reloadTimeoutsFromSettings()
{
    RoofParams p = _buildParams();
    portENTER_CRITICAL(&_parMux);
    _parNew = p;
    _parDirty.store(true);
    portEXIT_CRITICAL(&_parMux);
}
