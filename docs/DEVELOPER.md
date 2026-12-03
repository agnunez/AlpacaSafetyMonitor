# Developer guide

Architecture deep-dive and extension how-tos for AlpacaSafetyRoR (firmware 2.1.x). User documentation is in [../README.md](../README.md), hardware in [hardware/HARDWARE.md](hardware/HARDWARE.md), the history of design decisions in [../REVIEW.md](../REVIEW.md).

## 1. Build environment

| Item | Value | Why |
|---|---|---|
| Platform | `espressif32@6.4.0` (Arduino core 2.0.x, ESP-IDF 4.4) | An unpinned platform pulled Arduino core 3.x, which breaks the async web server stack and changes the IDF task watchdog API. The code relies on the 4.4 `esp_task_wdt_init(timeout, panic)` signature. |
| Web server | `ESP32Async/ESPAsyncWebServer@3.12.1` + `ESP32Async/AsyncTCP@3.6.1` | The maintained fork; the old me-no-dev repos are unmaintained. 3.6.0 had published advisories (CRLF injection, multipart-boundary DoS) and more concurrency failures. Still requires Arduino core 2.0.x. |
| Others | ArduinoJson 6.21.5, Adafruit MLX90614 2.1.5 / BME280 2.2.4 / BusIO 1.14.5 / Unified Sensor 1.1.14, PubSubClient 2.8 | All pinned for reproducible builds. |
| Native tests | `[env:native]`, `-std=gnu++14`, `test_build_src = no`, `lib_ignore = AlpacaServerESP32` | Host unit tests of the pure `lib/*Core` code. |

The host compiler on the Windows development machine is MinGW gcc 6.3, so **pure code is C++14 and must avoid anything newer** (no `std::optional`, no structured bindings, no `constexpr` `if`). Commands: `pio run` (default env `esp32dev`), `pio run -t upload` (includes the web UI), `pio test -e native`.

## 2. Layers

```
                  +--------------------------------------------------------------+
 pure C++14       | RoofCore  SafetyCore  SensorCore  SettingsCore  AlpacaCore   |  native tests
 (no Arduino)     +--------------------------------------------------------------+
                                     ^ used by
                  +--------------------------------------------------------------+
 Arduino / ESP32  | DomeController+drivers  SafetyEngine  SensorManager+sensors  |
                  | SettingsManager  WiFiManager  MqttClient  OTAHandler  ApiAuth|
                  | *Device (Alpaca)  main.cpp (REST routes, loop)               |
                  +--------------------------------------------------------------+
                  | lib/AlpacaServerESP32: AsyncWebServer, UDP discovery,        |
                  | AlpacaDevice base + type bases                               |
                  +--------------------------------------------------------------+
```

Rule: decisions live in the pure libraries and are tested on the host. The Arduino layer does I/O, owns the threads and translates. If you find yourself writing an `if` with safety meaning in `src/`, move it into a `*Core` library with a test.

| Library | Contents |
|---|---|
| `RoofCore` | `RoofStateMachine` (phases Idle / PreWarn / Reversal / Driving / RetryPause, debounce, endstop plausibility, STOP, override, retry), `RoofSupervisor` (effective safety, auto-close, classified retries, alarm), `IRoofDriver`, `IRoofIO`, `RoofTypes.h` (enums, `RoofParams`), `RoofSnapshot.h` (published status, `RoofPrecheck`) |
| `SafetyCore` | Magnus dew point, `aggregate()` (veto + weights), `normalizeThresholds`/`hysteresisStep`, `trendRatePerMin` |
| `SensorCore` | `Measurement` enum + `kMeasurementTable` (1:1 with ObservingConditions properties), `SensorHealthTracker`, `selectProvider`, `sqmFromLux` |
| `SettingsCore` | `Settings` structs, `SettingsValidator` (all sections + pin conflicts + API key), `migrateV1ToV2`, boot-time `SettingsSanitizer`, `AuthThrottle`, initial AP password rule |
| `AlpacaCore` | ASCOM error numbers, `buildResponse` (typed, escaped JSON), strict `parseBool/Int32/UInt32/Double`, `StateList` (DeviceState), `makeUuid`, `iequals` |

## 3. Runtime model

### 3.1 Threads and ownership

| Thread | Core / prio | Owns (exclusive use) | May use (read only / thread-safe) | Must not |
|---|---|---|---|---|
| **roof task** (`DomeController::taskLoop`) | 1 / 3, 10 ms, TWDT 5 s | `RoofStateMachine`, `IRoofDriver`, `IRoofIO`, `RoofSupervisor`, roof GPIO | `SafetyEngine::snapshot()` (atomics), parameter hand-over (`_parNew` under spinlock), command queue (receive), event queue (send, non-blocking) | I2C, WiFi/HTTP, NVS, SPIFFS, MQTT, Serial output, blocking calls |
| **loop()** (Arduino `loopTask`) | 1 / 1, `delay(50)` | I2C bus and all sensors (`SensorManager::update`), `SafetyEngine`, `SettingsManager` writes (`service()`), `AlpacaServer::service()` (settings.json), `MqttClient`, `WiFiManager::loop()`, `reconfigureI2C()` | `DomeController::snapshot()`, `popEvent()` | Long blocking operations (the supervisor closes the roof if the verdict goes stale, but avoid it) |
| **AsyncTCP task** (HTTP, Alpaca) | tcpip core | Nothing | `DomeController::snapshot()` + command API (queue send, atomic abort flag), sensor cached values (`SensorManager::read`, per-sensor spinlock), `SettingsManager::snapshot()`/`commit()` (marks a save), `SafetySnapshot` | SPIFFS / NVS writes, I2C, blocking waits, long computations |
| **WiFi / lwIP / timers** | IDF | WiFi stack | - | - |

Handover mechanisms:

- **Roof status:** the roof task copies a `RoofSnapshot` into `_snap` under a `portMUX` spinlock every tick; readers copy it out (`DomeController::snapshot()`).
- **Roof commands:** handlers run `RoofPrecheck` against the snapshot for an immediate `DomeCommandResult`, then enqueue a `RoofCmd` (depth 8). The real command is validated again inside the state machine. STOP/abort sets an atomic flag consumed first in each tick and never waits behind other commands.
- **Roof events:** the state machine and supervisor callbacks push small POD `RoofEvent`s (depth 24, `xQueueSend` with no wait; a dropped log event is harmless) that `loop()` drains for logging, NVS boot hint and MQTT.
- **Safety verdict:** `SafetyEngine` publishes `{verdict, updatedMs}` through two atomics. The supervisor treats a verdict older than `stale_safety_ms` as UNSAFE.
- **Sensor values:** `SensorBase` stages values in loop context and publishes a copy under a spinlock; Alpaca/MQTT readers only copy. No I2C outside loop.
- **Settings:** `SettingsManager` holds the live `Settings`. Handlers build a candidate (`snapshot()`), validate it, `commit()` it and the actual SPIFFS/NVS write is done by `service()` in `loop()`.
- **Parameter hand-over to the roof task:** `reloadTimeoutsFromSettings()` copies `RoofParams` under a spinlock and sets a dirty flag; the roof task applies them only while the roof is idle. Driver type and pins apply after a reboot.

### 3.2 Boot sequence (`setup()`)

1. `settings.begin()` - load/migrate `/config.json`, NVS secrets, dome identity; sanitise invalid stored values.
2. `domeController.begin()` - build the driver, **drive roof outputs to idle level** (before `pinMode(OUTPUT)`), derive boot state (position unknown unless an endstop says otherwise), start the roof task.
3. `wifiManager.begin()` (non-blocking), `alpacaServer.begin()` (loads server settings *before* listening so discovery advertises the real port), register routes.
4. `sensorManager.begin()`, `mqttClient.begin()`, register the three Alpaca devices, `alpacaServer.loadSettings()` (names only).

### 3.3 Main loop

`wifiManager.loop()`, `mqttClient.loop()`, drain roof events, `settings.service()` + `alpacaServer.service()` (skipped while an OTA writes), apply a pending I2C reconfigure, and every `measure_interval_ms` (minimum 3000): `sensorManager.update()` -> `safetyEngine.update()` -> MQTT publish on change / interval.

### 3.4 Roof state machine and supervisor

`RoofStateMachine` handles commands (`open/close/abort/clearError` only validate and set pending state; `update()` consumes it), debounced endstops/buttons, pre-warn beacon, reversal dead-time (measured from the last *driven* direction), move timeout, one state-machine retry after a timeout if the driver `canRetryAfterTimeout()`, endstop plausibility (minimum travel time, release time, both endstops, opposite endstop at rest), STOP button, and the RAM-only expiring override. Open is refused unless effective safety is SAFE or the override is active; Close is never blocked by safety.

`RoofSupervisor::evaluate()` is called every tick with the verdict snapshot, status, error cause, driver fault and override. It returns the effective safety, `requestClose`, and alarm state with raise/clear edges. Rules are in the README ("Safety behaviour") and in `test_supervisor`.

### 3.5 Storage model

| Store | Content | Written by |
|---|---|---|
| `/config.json` (SPIFFS, schema 2) | `schema_version`, `hardware`, `safety`, `mqtt`, `dome` (no secrets, no identity) | `SettingsManager::saveNow()` from `loop()`: write `/config.tmp`, re-read and parse it, remove old, rename. Boot recovers a lone valid `config.tmp`; an unparsable `config.json` becomes `config.bad.json`, defaults load and `/api/hardware` reports `config_recovered` |
| NVS `wifi` | stored networks (SSID, password, priority) | `saveWiFiCredentials` |
| NVS `sec` | `apihash` (SHA-256), `mqttpw`, `appw` | `_saveSecrets` |
| NVS `dome` | `uid` (identity), `state` (boot hint) | `saveDomeStateToNVS` from `loop()` |
| `/settings.json` (SPIFFS) | Alpaca server name/location/ports, device names/descriptions | `AlpacaServer::saveSettings()` from `loop()` |

Migration: a `config.json` without `schema_version` is v1; `settingscore::migrateV1ToV2` maps it (dome section falls back to the old NVS keys, secrets found in the file move to NVS) and the device keeps an open setup AP.

### 3.6 Settings change flow

```
HTTP POST -> auth -> parse JSON into candidate copy (readXxxJson, type errors -> ValidationResult)
          -> SettingsManager::validateCandidate (validateSettings + secrets)  -- 400 + field list on failure
          -> settings.commit(candidate)        (live copy + requestSave)
          -> side effects (reloadTimeoutsFromSettings, i2cReconfigPending, wifi list)
          -> reply, with reboot_required from SettingsManager::rebootRequired(before, after)
loop()    -> settings.service() performs the atomic write
```

## 4. How to add a sensor

Worked example: the **TSL2591** (`src/TSL2591Sensor.*`), which provides `SkyBrightness` and `SkyQuality` and is enabled by `hardware.tsl2591_enabled`.

### Step 1 - the measurement
`lib/SensorCore/src/SensorCore.h`: every ObservingConditions property already has a `Measurement` entry in `kMeasurementTable` (`property`, `alpacaName`, `jsonKey`, `unit`). If your quantity is one of them, nothing to add. For a new quantity append an enum value before `Count` and a table row (same order), then extend `test_sensors` (`test_table_*` checks the table round trip, unique keys and case-insensitive lookup). A property that is not part of the ASCOM interface needs an Alpaca/MQTT consumer written by hand.

### Step 2 - pure logic first
Put conversions in `SensorCore` with native tests. TSL2591: `sqmFromLux(lux, offset, saturated)` (`mag/arcsec^2 = log10(lux/108000) / -0.4 + offset`, NaN for non-positive, non-finite or saturated input) with tests in `test/test_sensors/test_main.cpp` (`test_sqm_*`). Do range checks with `sensorcore::inRange` (NaN -> false).

### Step 3 - the sensor class
Derive from `SensorBase` (`src/SensorBase.h`):

```cpp
class MySensor : public SensorBase {
public:
    bool begin() override;                 // probe the chip; call commitReconnected() on success
    bool read() override;                  // ONE short, non-blocking poll (loop() context only)
    const char* name() const override { return "MySensor"; }
    uint32_t provides() const override {   // bitmask of what you publish
        using namespace sensorcore;
        return measurementBit(Measurement::SkyBrightness);
    }
    void toJson(JsonObject& obj) const override;   // legacy per-sensor health JSON
    void applyConfig(const HardwareConfig&) override; // optional: re-read address on I2C reconfigure
};
```

Contract (see `TSL2591Sensor::read()`):

- `read()` stages values with `stage(Measurement, value)` then calls exactly one of `commitSuccess()` (fresh valid sample), `commitFailure()` (bus/chip error; counts towards DEGRADED after 1 and FAILED after 5 consecutive failures), or `commitNoValue()` (valid communication but no usable value, e.g. saturated: values become NaN, health unchanged). Never serve stale values as fresh.
- **Never block.** The TSL2591 is a two-phase state machine: one poll writes gain/integration and returns, a later poll (after two integration periods and `STATUS.AVALID`) reads the sample. Auto-gain moves one step per poll through a ladder and discards the sample taken at the old setting.
- **No I2C outside `begin()`/`read()`** - Alpaca and MQTT only see cached values through `SensorManager::read()`.
- Reconnect/backoff (10 s) and the health state machine come from `SensorBase` / `SensorHealthTracker`; do not reimplement them.
- Honour `Wire.setTimeOut` (50 ms is set by `SensorManager`).

### Step 4 - registration
`SensorManager::_beginSensors()` creates sensors once at boot (`kMaxSensors = 8`). **Registration order is provider priority**: for each measurement the first healthy registered sensor with a finite value wins (`selectProvider`). The TSL2591 is created only `if (hw.tsl2591_enabled)`. ObservingConditions decides a property is implemented with `provides(m)`: true once a sensor providing `m` has initialised successfully (in `_beginSensors()` or a later `tryReconnect()`; an atomic, sticky mask). A sensor absent since boot leaves its properties NotImplemented (value, `SensorDescription`, `TimeSinceLastUpdate` consistently, as ConformU requires); a started sensor without a valid value answers ValueNotSet, and `TimeSinceLastUpdate` answers -1 (ASCOM: never received).

### Step 5 - settings flag (if the sensor is optional or configurable)
Follow `tsl2591_enabled` / `sqm_offset` through every layer:

1. `lib/SettingsCore/src/SettingsTypes.h` - field in `HardwareConfig`.
2. `include/Config.h` - `DEFAULT_*`; `SettingsTypes.cpp` (`settingsApplyDefaults`) copies it.
3. `src/SettingsManager.cpp` - `writeHardwareJson` / `readHardwareJson` (use the `rdBool`/`rdNum` helpers so type errors reach the `ValidationResult`).
4. `lib/SettingsCore/src/SettingsValidator.cpp` - range / pin checks (`sqm_offset` is -20..20); add any pin to `validatePinConflicts`.
5. `lib/SettingsCore/src/SettingsSanitizer.cpp` - register numeric fields so a corrupt stored value is replaced at boot.
6. `SettingsManager::rebootRequired` - add the field if it only applies after reboot (sensor creation does).
7. `web/setup.html` + `web/js/app.js` - Hardware tab control, load and save.
8. Tests in `test/test_settings` (validator accepts/rejects, sanitiser, migration default).

### Step 6 - safety use (optional)
`SafetyEngine` only evaluates four metrics (temperature, sky temperature, humidity, dew margin) from `Temperature`, `SkyTemperature`, `Humidity`, `DewPoint`. A new measurement does not influence safety unless you add a metric: extend `MetricIndex`, `SafetyConfig`, the JSON read/write, the validator, `_evaluateMetrics()`/`_computeAggregate()` and the tests. Veto semantics (invalid veto data => UNSAFE) then apply automatically.

### Step 7 - docs and tests
Add a row to the README ObservingConditions table, HARDWARE.md (address, supply, mounting), and CHANGELOG.

## 5. How to add an Alpaca device (example: Switch)

The server supports up to `ALPACA_MAX_DEVICES = 8`. A device is a class deriving from a **type base** that derives from `AlpacaDevice`.

### Step 1 - type base in `lib/AlpacaServerESP32/src/`
Model it on `AlpacaSafetyMonitor.h/.cpp`:

```cpp
class AlpacaSwitch : public AlpacaDevice {
protected:
    int interfaceVersion() const override { return 3; }          // ISwitchV3
    const char* setupTab() const override { return "tab-devices"; }
    AlpacaSwitch() { strcpy(_device_type, "switch"); }          // lower case: used in the URL
    virtual void aGetMaxSwitch(AsyncWebServerRequest*) = 0;
    virtual void aGetSwitchValue(AsyncWebServerRequest*) = 0;
    virtual void aPutSetSwitchValue(AsyncWebServerRequest*) = 0;
public:
    const char* deviceTypeName() const override { return "Switch"; }   // ConfiguredDevices DeviceType
    void registerCallbacks() override;
};
void AlpacaSwitch::registerCallbacks() {
    AlpacaDevice::registerCallbacks();                 // common members + jsondata + setup redirect
    createCallBack(LHF(aGetMaxSwitch), HTTP_GET, "maxswitch");
    createCallBack(LHF(aGetSwitchValue), HTTP_GET, "getswitchvalue");
    createCallBack(LHF(aPutSetSwitchValue), HTTP_PUT, "setswitchvalue");
}
```

### Step 2 - implementation in `src/`
Derive `SwitchDevice : public AlpacaSwitch`, take its dependencies by reference (like `DomeDevice(DomeController&)`), implement the pure virtuals, and:

- Use `_alpacaServer->requireInt32/Double/Bool/String(request, "Id", v)` for parameters (they answer HTTP 400 for missing/invalid input and return false), and `respondBool/Int/Double/String/Raw/Ok/Error` for results. Out-of-range ids: `respondError(r, ErrInvalidValue, "...")`.
- Use the ASCOM error numbers in `alpaca::ErrorNumber` (`ErrNotImplemented` 0x400, `ErrInvalidValue` 0x401, `ErrValueNotSet` 0x402, `ErrNotConnected` 0x407, `ErrInvalidOperation` 0x40B, `ErrActionNotImplemented` 0x40C).
- Override `writeDeviceState(alpaca::StateList&)` to feed `GET devicestate` (omit unimplemented properties; `addDouble` drops NaN). `TimeStamp` is added automatically when the wall clock is set.
- Override `supportedActions()` / `executeAction()` for custom Actions (results must be strings; check `apiAuthorized(request)` for state-changing ones).
- Override `aReadJson`/`aWriteJson` only for the setup form (generic `General` name/description is handled by the base; keep live state under `State` with `#` keys, which the form shows read-only; nothing safety-relevant may be read from it).
- Set `_device_desc` in the constructor; set a persistent `_device_uid` in `begin()` only if the identity must come from your own storage (otherwise a deterministic UUID is generated in `setDeviceNumber()` from type + MAC + number).

### Step 3 - registration in `main.cpp`
```cpp
SwitchDevice switches(/* deps */);
...
switches.begin();
alpacaServer.addDevice(&switches);   // before alpacaServer.loadSettings()
```
`addDevice` assigns the device number (count of same-type devices already registered), registers all callbacks and the `/setup/v1/switch/N/setup` redirect.

### What you get for free
`connected` (GET/PUT sets the flag, not a toggle), `connect`, `disconnect`, `connecting` (always false: synchronous), `description`, `driverinfo`, `driverversion` (= `FW_VERSION`), `interfaceversion`, `name`, `supportedactions`, `action`, `devicestate`, `commandblind/bool/string` (NotImplemented), JSON responses with correct typing/escaping, transaction IDs (uint32, atomic server counter), and **NotConnected (0x407)** for every member registered with `createCallBack(..., requiresConnection = true)` (the default). Pass `false` only for members that must always work. "Connected" is only a client flag: firmware logic keeps running regardless.

### Native tests
The HTTP layer is not natively testable (`lib/AlpacaServerESP32` is excluded from env native). Put anything with logic into `AlpacaCore` or a new `*Core` and test it there (`test/test_alpaca`: response builder, parsing, StateList, UUIDs). Keep the device class a thin adapter: parse -> call controller -> respond. Then run ConformU against the device.

## 6. How to add a roof driver back-end

A back-end turns `DriveCmd {Stop, Open, Close}` into physical outputs. Existing: `HBridgeDriver` (BTS7960: LEDC PWM ramp, dual current sense with overcurrent + blanking), `GateLevelDriver` (one level output), `NullRoofDriver` (`DriverType::None`).

### The contract (`lib/RoofCore/src/IRoofDriver.h`)

| Method | Contract |
|---|---|
| `bool begin()` | Configure outputs. **Preload the idle level with `digitalWrite` BEFORE `pinMode(OUTPUT)`** so the pin never glitches; the idle level must be the state in which the roof does not move (H-bridge: EN LOW and both PWM LOW; gate kit: the "close" level). Return false and set `DriverFault::Unconfigured` if a required pin is missing. Called in `setup()` before WiFi/sensors. |
| `void drive(DriveCmd, now)` | Apply a command. `Stop` must switch everything off. Must not block. Called only from the roof task. |
| `void emergencyStop()` | Immediate off, no ramp. |
| `void update(now)` | Periodic housekeeping each tick (ramp, current sampling, fault detection). Non-blocking, no I2C. |
| `bool canStopMidTravel()` | False for a kit that cannot be stopped: the state machine answers `NotSupported` to abort. |
| `bool canRetryAfterTimeout()` | True if one automatic retry after a timeout is sensible (H-bridge yes; gate kit no, because re-triggering a kit level may do something else). |
| `DriverFault fault()` / `clearFault()` | `None`, `Overcurrent`, `SenseSaturated`, `Unconfigured`. A fault puts the state machine in Error (`ErrorCause::DriverFault`); the supervisor retries an overcurrent once and raises the alarm for other faults. |
| `const char* name()` | Shown in `/api/dome` (`driver_name`). |

Timing (`now`) is a wrapping millisecond counter: compare with `(uint32_t)(now - start)`.

### Steps

1. `lib/RoofCore/src/RoofTypes.h`: add a value to `DriverType`.
2. Implement `MyDriver : public IRoofDriver` in `src/` (Arduino code is fine here); keep decisions that can be tested (ramp curves, fault thresholds) in a pure helper.
3. Settings: add the pins/parameters to `DomeConfig` (`SettingsTypes.h`), `Config.h` defaults, `readDomeJson`/`writeDomeJson`, `SettingsValidator::validateDome` (output/input capability, ADC1 for analog sense) and `validatePinConflicts`, the sanitiser, `rebootRequired`, the Dome tab in the UI.
4. `DomeController::begin()`: map the new `driver_type` value to your class (`_driver.reset(new MyDriver(cfg))`). Driver changes need a reboot; `/api/dome` requires `confirm_driver_change` and an idle roof.
5. Document the wiring in HARDWARE.md (and an SVG if useful).

### Tests with fakes
`test/test_roof/test_main.cpp` defines `FakeDriver : IRoofDriver` (configurable `canStop`/`canRetry`/`fault`, call counters, last command times) and `FakeIO : IRoofIO` (endstop/button booleans, beacon). Build a `RoofStateMachine(driver, io, params)`, advance a fake clock and assert on status, `errorCause()` and the driver call log. Cover at least: normal open/close, timeout and retry behaviour (with `canRetry` true and false), abort when `canStop` is false, fault handling, reversal dead-time. `test/test_supervisor/test_main.cpp` covers the supervisor against the same enums (add a case when your driver introduces a new fault class and classify it in `RoofSupervisor::handleError`). Real-pin behaviour (idle level during reset) can only be checked with a multimeter: see the HARDWARE.md checklist.

## 7. Testing

```
pio test -e native
```

| Suite | Covers |
|---|---|
| `test_roof` | state machine: commands, phases, timers (including wrap), reversal, endstop plausibility, STOP, override, gate vs H-bridge behaviour |
| `test_supervisor` | effective safety, boot grace, stale verdict, auto-close, retries, alarm, manual recovery, command pre-checks |
| `test_safety` | dew point, aggregate/veto, thresholds normalisation, hysteresis, trend slope |
| `test_sensors` | measurement table, health tracker, provider selection, SQM |
| `test_alpaca` | error numbers, response builder (escaping, NaN), parameter parsing, DeviceState, UUIDs |
| `test_settings` | validator per section, pin conflicts, migration, sanitiser, auth throttle |

Hardware-facing code (`src/*`) has no automated tests; changes there need a bench test and, for the Alpaca layer, ConformU.

## 8. Pitfalls

- Do not add SPIFFS/NVS/MQTT/I2C calls to the roof task or to async handlers (see the thread table).
- Do not apply unvalidated input: always build a candidate and run `validateCandidate`.
- Do not return or log secrets (API key, passwords).
- The Alpaca device members are unauthenticated by design; do not put configuration or secrets behind them.
- `FW_VERSION` is defined only in `include/version.h`.
- After changes to `web/`, rebuild and flash the firmware (the UI is embedded; `uploadfs` is not needed).
- Do not serve the web UI from SPIFFS: the partition is small (a full image was silently truncated by `mkspiffs`) and concurrent SPIFFS reads returned short data under browser load. SPIFFS holds only `/config.json` and `/settings.json`.

### Web UI embedding pipeline

1. `scripts/web_assets.py` (`extra_scripts = pre:` in `platformio.ini`) gzips every file in `web/` at build time; files already ending in `.gz` are taken as is.
2. It generates `$BUILD_DIR/web_assets/web_assets_data.h` (the gzipped bytes of every asset).
3. `src/WebUi.cpp` (`registerWebUi()`, called from `main.cpp`) serves them from flash at `/setup`, `/js/*`, `/css/*`: exact path match only, `Content-Encoding: gzip`, an ETag (hash of the content, `304` on a matching `If-None-Match`) and `Cache-Control: no-cache`, so browsers revalidate cheaply and never keep an old UI after a firmware update.

To add a UI file, put it in `web/` and rebuild.
