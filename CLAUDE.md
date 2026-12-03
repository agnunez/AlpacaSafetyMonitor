# AlpacaSafetyRoR (firmware 2.1.x)

ESP32 (DoitWiFi-32 DevKit) firmware: ASCOM Alpaca SafetyMonitor + ObservingConditions + Dome (shutter only) for a roll-off roof. Docs: `README.md` (users), `docs/DEVELOPER.md` (architecture, extension how-tos), `docs/hardware/HARDWARE.md` (pins, wiring), `CHANGELOG.md`, `REVIEW.md` (review findings + status).

## Build and test

```
pio run                            # compile (default env esp32dev; the native env is only for tests)
pio run -t upload                  # flash firmware (includes the web UI; no uploadfs needed)
pio device monitor                  # 115200 baud
pio test -e native                  # host unit tests (180 cases, no hardware)
```

`pio` may not be on PATH on Windows: `~/.platformio/penv/Scripts/pio.exe`.

- **Platform pin:** `espressif32@6.4.0` (Arduino core 2.0.x, IDF 4.4). Do not unpin: newer pioarduino/Arduino 3.x breaks the async web server stack (the unpinned platform previously pulled Arduino 3.x and broke ESPAsyncWebServer). The libraries are pinned too: ESP32Async/ESPAsyncWebServer 3.12.1 and AsyncTCP 3.6.1 (3.6.0 had published advisories; Arduino core 2.0.x is still required) (the maintained fork; the old me-no-dev repo is unmaintained), ArduinoJson 6.21.5, Adafruit libs, PubSubClient 2.8.
- Partition table `partitions.csv`: two 1.5 MB OTA slots, 320 KB SPIFFS (config files only, no UI), 20 KB NVS.
- `FW_VERSION` lives only in `include/version.h`.

## Structure

- `include/Config.h` - every default (GPIOs, timing, thresholds, AP password). `include/version.h`.
- `lib/RoofCore` (state machine, supervisor, `IRoofDriver`, `IRoofIO`), `lib/SafetyCore`, `lib/SensorCore`, `lib/SettingsCore` (types, validator, migration, sanitiser, auth throttle), `lib/AlpacaCore` (response builder, error numbers, parsing) - **pure C++14, no Arduino, native tests**.
- `lib/AlpacaServerESP32` - Async HTTP/UDP Alpaca server, `AlpacaDevice` base and device-type bases (`AlpacaDome`, `AlpacaSafetyMonitor`, `AlpacaObservingConditions`). Excluded from the native env.
- `src/` - Arduino layer: `main.cpp` (wiring, REST routes, loop), `DomeController` (roof task) + `HBridgeDriver` / `GateLevelDriver` / `NullRoofDriver` / `ArduinoRoofIO`, `SafetyEngine`, `SensorManager` / `SensorBase` / `BME280Sensor` / `MLX90614Sensor` / `TSL2591Sensor`, `SettingsManager`, `WiFiManager`, `MqttClient`, `OTAHandler`, `ApiAuth`, `*Device` (Alpaca implementations).
- `web/` web UI (jQuery + Bootstrap, tabs: Status, WiFi, Devices, Hardware, Safety, Dome, MQTT, OTA, Backup), EMBEDDED in the firmware: `scripts/web_assets.py` (pre-script) gzips it into a generated header in the build dir and `src/WebUi.cpp` serves it from flash (exact paths, gzip, ETag/304, no-cache). Never serve the UI from SPIFFS. UI changes need a firmware rebuild/flash. `test/test_*` Unity suites.

## Architecture

Top-level instances in `main.cpp` receive their dependencies by reference.

**Tasks / threads**
- **Roof task** (`DomeController::taskLoop`): core 1, priority 3, 10 ms period, task watchdog 5 s. The ONLY user of the state machine, driver and supervisor after `begin()`. No I2C, network, NVS, MQTT, Serial or SPIFFS in it.
- **Arduino `loop()`** (core 1, priority 1): WiFi/MQTT service, sensor polling (I2C), safety evaluation, roof event handling (log, NVS boot hint, MQTT), deferred settings/Alpaca saves.
- **AsyncTCP task**: HTTP handlers and Alpaca. Handlers read cached values / snapshots and only enqueue work.

**Data flow:** `SensorManager.update()` (loop) -> `SafetyEngine.update()` -> lock-free `SafetySnapshot` (verdict + timestamp) -> roof task: `RoofSupervisor` -> effective safety (SAFE only if verdict SAFE and age <= 30 s; 90 s boot grace) + auto-close requests -> `RoofStateMachine` -> `IRoofDriver`. Status goes out through `RoofSnapshot` (spinlock copy). Alpaca `IsSafe` = effective safety.

**Queues:** roof command queue (depth 8; open/close/clearError/override; STOP/abort bypasses it through an atomic flag), roof event queue (depth 24, roof task -> loop). Sensors publish cached values under a per-sensor spinlock.

**Storage (schema v2):** `/config.json` (SPIFFS) all application settings without secrets; NVS for secrets and identity (WiFi networks, API key SHA-256, MQTT password, AP password, dome unique id, last-state hint); `/settings.json` only Alpaca names/descriptions/ports. Saves are atomic (tmp + verify + rename) and happen only from `loop()` (`requestSave()` + `service()`). v1 configs migrate automatically.

**Safety rules:** per-metric hysteresis; veto metrics (unsafe OR invalid -> UNSAFE; default veto: sky temperature); weighted advisory metrics need score > 0.5; stale/failed sensor data -> invalid; level-triggered supervisor with retries and alarm; override is RAM-only and expires.

## Conventions

- Pure logic goes in `lib/*Core` with native tests; the Arduino layer stays thin. Write C++14 (the native env uses MinGW gcc 6.3, `-std=gnu++14`).
- **No SPIFFS/NVS writes from async handlers**: mark a save and let `loop()` perform it. **No MQTT, NVS, I2C, Serial or network in the roof task**: post a `RoofEvent`.
- All settings changes go through a candidate: parse -> `SettingsManager::validateCandidate` (`SettingsValidator`, all sections + cross-section pin conflicts) -> `commit` (hands the candidate to `loop()`, which applies it with `applyPending()`; `loop()` is the only writer of the live settings, handlers read consistent copies with `snapshot()`). On failure return HTTP 400 with the field list and apply nothing. Secrets are never returned or exported.
- Every GPIO / timing / threshold default lives in `include/Config.h` as `DEFAULT_*`; `settingsApplyDefaults()` copies them.
- Roof outputs must be driven to their idle level BEFORE `pinMode(OUTPUT)`; time values are wrapping `uint32_t` compared with `(uint32_t)(now - start)`.
- State-changing REST routes call `apiRequireAuth(request)` first. POST handlers use `AsyncCallbackJsonWebHandler` (heap-allocated, `addHandler`); GET handlers use `server->on()`.
- Alpaca device members use `createCallBack()` (NotConnected enforced unless `requiresConnection=false`), errors via `respondError(r, ErrXxx, msg)` with plain ASCOM error numbers, strict parameter parsing via `require*()`.
- Sensors derive from `SensorBase`, declare what they provide as `Measurement` bits; never touch I2C outside `read()`/`begin()` (loop context).
- Update `CHANGELOG.md` for user-visible changes; keep README tables and `docs/hardware/HARDWARE.md` in line with the code.

## Key endpoints

- Web UI: `GET /setup` (`/` redirects there). Setup AP: SSID = hostname, `http://192.168.4.1/setup`.
- REST (see README for the full table and auth): `/api/hardware`, `/api/safety`, `/api/safety/state`, `/api/dome` (GET live state, POST settings + `safety_override`), `POST /api/dome/{open,close,abort,clear_error}` (auth, JSON result), `/api/mqtt`, `/api/sensors/health`, `GET /api/system` (uptime/heap diagnostics, no auth), `/api/settings/export|import`, `/api/wifi/{scan,status,networks,connect,ap}`, `/api/ota/{version,upload,fs}`.
- Alpaca: UDP discovery 32227; `/management/*`; `/api/v1/{safetymonitor,observingconditions,dome}/0/*` (ObservingConditions implements only measurements whose sensor has initialised at least once; `TimeSinceLastUpdate` -1 = never read); `/setup/v1/<type>/0/setup`; `PUT /management/v1/server/save`.
- Auth: optional API key, header `X-Api-Key` (or `apikey` parameter); no key set = open. Alpaca device members are intentionally unauthenticated.

## Hardware

Back-ends: `driver_type` 0 None (roof stays in Error "unconfigured"), 1 BTS7960 H-bridge (GPIO 25/26/27, IS 34/35), 2 gate kit level input (GPIO 25, ON = open, OFF = close; kit closes the roof on ESP32 reset). Endstops 32/33 (NC to GND, default `endstop_active_low=false`), buttons 39/36/4, beacon 13, WiFi LED 23, I2C SDA 22 / SCL 21 (BME280 0x76, MLX90614 0x5A, TSL2591 0x29 optional). See `docs/hardware/HARDWARE.md`.

## Status

Not validated with roof hardware or sensors. ConformU 4.0 on a bare board (no sensors, driver None): SafetyMonitor, ObservingConditions and Dome 0 errors/warnings/issues, Alpaca protocol clean for all three (2.1.2). Not yet run with sensors or a roof driver. Do not claim more in docs. Web UI load test (6 parallel connections, 270 requests): 0 failures after embedding.
