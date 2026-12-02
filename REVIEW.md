# AlpacaSafetyRoR — Code Review (2026-12-02)

Scope: the whole firmware (`src/`, `lib/AlpacaServerESP32/src/`), the web UI (`data/www/`), the docs and repo hygiene. Reviewed at commit `9b3d317`.
Paths are relative to the repo root. Severity: **C** = critical (roof/safety or protocol broken), **H** = high, **M** = medium, **L** = low.
**Status after the refactor (2026-12-02, HEAD 193449c) is in the table at the end of this file.** The findings below are kept as written at review time.

Items marked ✔ were confirmed by hand in the source. The rest come from a full read-through but have not been tested on hardware.

---

## A. Roof & safety logic

| # | Sev | Finding | Where | Suggested fix |
|---|-----|---------|-------|---------------|
| A1 ✔ | C | Auto-close only fires on a safe→unsafe *edge*. The device boots UNSAFE (`_issafe=false`), so if the roof is open at boot (after a power cut during a storm) it is **never closed**. A close that ends in Error (timeout or abort) is never retried. | `src/SafetyMonitorDevice.cpp:32`, `src/SafetyEngine.h:62`, `src/SafetyMonitorDevice.h:15` | Make auto-close level-triggered: a "roof supervisor" that keeps commanding close while the state is not SAFE and the roof is not Closed, with backoff and retry after Error. Run it at boot. |
| A2 ✔ | C | Safety is a weighted vote: SAFE when `score > 0.5`. Cloudy or rainy sky with 3 good BME metrics gives 0.75, which is **SAFE**. If the MLX fails, the sky metric is simply dropped, and only "all sensors failed" forces UNSAFE. | `src/SafetyEngine.cpp:32`, `:188`, `:196-199` | Add per-metric **veto** flags (sky/rain/wind are vetoes by default). A failed veto sensor means UNSAFE. Keep weights only for advisory metrics. |
| A3 ✔ | C | Relay polarity is hard-coded active-HIGH. On an active-LOW relay board, `digitalWrite(LOW)` *energises* the motor. The pins also float for up to 30 s or more before `domeController.begin()` (WiFi wait first). | `src/DomeController.cpp:35-41,134-141`, `src/main.cpp:50-56,307` | Add a `relay_active_low` setting. Drive the outputs to their safe level as the **first** thing in `setup()`. |
| A4 | H | No task watchdog. WiFi reconnect busy-waits up to 15 s per network (about 45 s for 3, retried every 15 s), and MQTT `connect()` also blocks. Both run in the same `loop()` as `domeController.update()`, so endstop debounce and move timeout freeze **while the motor runs**. | `src/WiFiManager.cpp:417-430,129-143`, `src/MqttClient.cpp:40-45`, `src/main.cpp:345` | Make WiFi/MQTT non-blocking state machines, run the dome in its own high-priority task, and enable `esp_task_wdt`. |
| A5 | H | Deadlines are compared as absolute values (`now >= _deadline`), which breaks when `millis()` wraps after 49.7 days. `0` is also used as the "no deadline" marker. | `src/DomeController.cpp:256,266,275` | Use `(int32_t)(now - start) >= dur` and a separate `bool armed`. |
| A6 | H | After a timeout `_motorDir` is `None`, so a reverse command during the retry pause skips the reversal dead-time. | `src/DomeController.cpp:249-257,297` | Track the *last driven* direction separately from the current one. |
| A7 | M | Boot can restore an `Opening`/`Closing` hint from NVS while the motor is off. The timeout needs the motor running, so the status never clears, and the hint is never updated to Open/Closed. | `src/DomeController.cpp:74-94,152-154,295` | At boot, map Opening/Closing to Error (unknown position) unless an endstop says otherwise. Persist the final states. |
| A8 | C | `Safety_Monitor_Status` is writable: it is read from POSTed jsondata and from `/settings.json` at boot, so **IsSafe=true can be forced** until the next evaluation. | `src/SafetyMonitorDevice.cpp:85,133` | Make it read-only (`#` prefix) and never restore it. |
| A9 | H | The `SetSafetyOverride` Action needs no authentication **and** is saved to NVS (it survives reboot), so "open while unsafe" stays armed indefinitely. | `src/DomeDevice.cpp:128-131`, `src/DomeController.cpp:213` | Keep the override in RAM only, with an expiry (e.g. 30 min), and put it behind auth. |
| A10 | H | No locking between the AsyncTCP task (web/Alpaca handlers) and `loop()`: dome commands, `SafetyConfig` writes, cached sensor floats and settings writes all race. | `src/DomeDevice.cpp:70,83,93`, `src/SafetyMonitorDevice.cpp:56-81`, `src/ObservingConditionsDevice.cpp:27-33` | Handlers only *enqueue* commands (a FreeRTOS queue). Shared state is read via a snapshot under a mutex. |
| A11 | M | Pin validation only checks `>=0` and open≠close. Clashes with the endstop/I2C/LED pins and use of input-only GPIO 34–39 are not checked. `move_timeout_ms=0` causes an instant timeout. Changing `endstop_active_low` is not flagged as needing a reboot. | `src/DomeController.cpp:24-26`, `src/main.cpp:254-258` | Central validation (see D1). |
| A12 | L | With both endstops active (Error), a Close command switches the relay on and off in the same `update()`. | `src/DomeController.cpp:309-312` | Refuse to drive while in the both-endstops fault. |

## B. ASCOM Alpaca conformance

| # | Sev | Finding | Where |
|---|-----|---------|-------|
| B1 ✔ | C | Error numbers are COM HRESULTs (`0x80040400`) printed with `%i`, so clients receive `-2147220480` instead of `1024` (0x400). **Every** error code is unrecognisable. | `lib/.../AlpacaHelpers.h:45-58`, `AlpacaServer.cpp:211,216` |
| B2 ✔ | C | `PUT connected` toggles state and ignores the `Connected` parameter. Sending `true` twice leaves the device disconnected. | `lib/.../AlpacaDevice.cpp:86-88` |
| B3 | C | `_isconnected` is never checked, so NotConnected (0x407) is never returned. | — |
| B4 | H | All devices claim InterfaceVersion 3 but do not implement `connect`, `disconnect`, `connecting` or `devicestate` (Platform 7). ObservingConditions should be v2 or implement those members. | `AlpacaSafetyMonitor.h:4`, `AlpacaObservingConditions.h:4`, `AlpacaDome.h:4` |
| B5 | H | `supportedactions` lists every interface member (with duplicates) because `devicemethod` defaults to true. It should list only real Actions (`SetSafetyOverride`, `GetSafetyOverride`). Action results are bools rather than strings. | `AlpacaDevice.h:20`, `AlpacaDevice.cpp:16-25`, `src/DomeDevice.cpp:128-133` |
| B6 | H | ObservingConditions: `rainrate`, `skybrightness`, `skyquality`, `wind*` return 0.0 instead of NotImplemented, and `starfwhm` returns turbulence dB. `sensordescription`/`timesincelastupdate` ignore `SensorName`. `timesincelastupdate` is always 0. `refresh` reads a non-existent parameter. `averageperiod` accepts anything. | `src/ObservingConditionsDevice.cpp:35,61-140` |
| B7 | H | NaN readings are formatted with `%0.5f` and sent as `"nan"`, or as invalid JSON (`-nan`). Values before the first reading are 0.0. Both cases should return ValueNotSet (0x402). | `AlpacaServer.cpp:185,215-218`, `src/SensorManager.cpp:80-115` |
| B8 | H | Invalid or missing parameters fall back to `toInt()`/`toFloat()` = 0. There is no HTTP 400 and no strict bool parsing. | `AlpacaServer.cpp:132-158`, callers ignore the return value |
| B9 | H | The JSON response builder decides whether to quote a value from its first character, does no escaping, and truncates at 512 bytes (`_supported_actions` alone can reach 512). | `AlpacaServer.cpp:205-218`, `AlpacaDevice.h:13` |
| B10 | H | Dome UniqueID and name are overwritten by `setDeviceNumber()` after `begin()`. The UID buffer (32) is too small for `observingconditions#<mac>NN` (34), so it is truncated. | `src/DomeDevice.cpp:11,19`, `AlpacaDevice.cpp:67-68`, `AlpacaDevice.h:10` |
| B11 | M | Dome `slewing` is always false; ASCOM requires true while the shutter moves. `PUT slaved=false` should succeed. | `src/DomeDevice.cpp:34-45` |
| B12 | M | ClientTransactionID is parsed as a signed `toInt` (the spec type is uint32). ServerTransactionID uses a non-atomic `++` on a `volatile int`. | `AlpacaServer.cpp:196-203`, `AlpacaServer.h:25` |
| B13 | M | The device setup page is registered at `/api/v1/{type}/{n}/setup` instead of `/setup/v1/...`. The dome's spec-correct page is probably shadowed by the static `/setup` prefix handler. `/links` points the dome to an unregistered URL. | `AlpacaDevice.cpp:44,66`, `AlpacaServer.cpp:72,271`, `src/DomeDevice.cpp:144` |
| B14 | M | `loadSettings()` runs after `begin()` and may change the TCP port, so discovery advertises a port the server is not listening on. | `src/main.cpp:327`, `AlpacaServer.cpp:251,283` |
| B15 | M | `GET /save_settings` writes SPIFFS from the async callback (blocking, a state change on GET, deletes the old file before writing). | `AlpacaServer.cpp:86-91,304-317` |
| B16 | L | Unknown routes return 400; outside `/api` they should return 404. Every response is echoed to Serial (`debug=true`). | `AlpacaServer.cpp:35-38,191-194`, `AlpacaServer.h:43` |

## C. Sensors & safety maths

| # | Sev | Finding | Where |
|---|-----|---------|-------|
| C1 | H | The dew point uses `T-(100-RH)/5`, which is poor below 50% RH, so the "dew margin" metric is just humidity again (counted twice). Use the Magnus formula. | `src/BME280Sensor.cpp:46` |
| C2 | M | The cloud cover formula `100+6*sky` is uncalibrated and ignores ambient temperature. The AAG-style `tsky_calc` is fine. | `src/MLX90614Sensor.cpp:54-56,97-114` |
| C3 | M | The MLX I2C address setting is ignored (hard-coded 0x5A). `reconfigureI2C()` is never called, so I2C pin changes need an undisclosed reboot. | `src/MLX90614Sensor.cpp:12`, `src/SensorManager.cpp:41,171` |
| C4 | M | No I2C bus recovery and no `Wire.setTimeOut`. Values are not range-checked, only tested for NaN. Repeated `begin()` on reconnect may leak memory in the Adafruit libraries (needs checking). | `src/BME280Sensor.cpp:36,59-69` |
| C5 | M | Trend analysis: NaN samples disable it for about 5 min. The rate is divided by the full window even when the buffer is partly filled, and by N instead of N−1 intervals. The remainder of the sample accumulator is lost. One threshold is shared by %RH/min and °C/min. `_tempRate` is unused. | `src/SafetyEngine.cpp:220-252` |
| C6 | M | Thresholds entered in reverse (arm/disarm swapped) make a metric oscillate every cycle. | `src/SafetyEngine.cpp:102-112` |
| C7 | L | Noise dB: `static cbIdx` is shared by all instances, `idx` is unused, and the sum covers all 24 slots whatever the count. | `src/MLX90614Sensor.cpp:126-144` |

## D. Settings & storage

| # | Sev | Finding | Where |
|---|-----|---------|-------|
| D1 | H | No validation on any POST, on import, or on `aReadJson`. Values are silently narrowed to `int8_t`/`uint8_t`. Weights are not limited to 0..1. | `src/main.cpp:127-301`, `src/SettingsManager.cpp:447-487` |
| D2 | H | Save deletes `/config.json` and then writes it. A power cut in between means the config silently falls back to defaults. No schema version. | `src/SettingsManager.cpp:359-372,396-397` |
| D3 | M | Settings live in three stores: NVS (WiFi, dome), `/config.json` and `/settings.json` (Alpaca, which also holds safety config and IsSafe). That gives two sources of truth. | `src/SettingsManager.cpp:199-285`, `src/SafetyMonitorDevice.cpp:78-85` |
| D4 | M | Import overwrites the dome `unique_id`, cloning the identity of another unit. Pin changes from an import are not applied until reboot. | `src/SettingsManager.cpp:184-185,466` |
| D5 | H | Secrets exposed without auth: `GET /api/mqtt` returns the MQTT password, and the export includes WiFi passwords. | `src/main.cpp:279`, `src/SettingsManager.cpp:434-439` |

## E. Network, web UI, security

| # | Sev | Finding | Where |
|---|-----|---------|-------|
| E1 | H | No authentication or CSRF protection anywhere: config, OTA upload, dome open/close, safety override. | all routes |
| E2 | H | OTA only checks the 0xE9 magic byte. If the image is bad, `Update.abort()` runs before `begin()`, so the handler likely replies "success" and reboots. No MD5 or size check. | `src/OTAHandler.cpp:29-40,56` |
| E3 | M | WiFi AP mode: the setup AP is open, has no `/` page (the captive portal won't pop up), never retries the stored networks, and stays in AP+STA after connecting. A slow router after a power cut leaves the unit stranded in AP mode. The hostname `alpaca_esp32` contains `_`, which is invalid in DNS. | `src/WiFiManager.cpp:102-158`, `src/Config.h:6` |
| E4 | M | XSS: scanned SSIDs (attacker-controlled), stored SSIDs, sensor names and DeviceName are put into the page with `.html()` without escaping. | `data/www/js/app.js:23,49,103,152,155,197` |
| E5 | M | MQTT: no LWT and no retained messages. The 256-byte default buffer probably drops the `sensors` payload. `reason` is not JSON-escaped. `publishSensorFailure` is never called. | `src/MqttClient.cpp:59-124` |
| E6 | H | The UI calls routes that do not exist: `POST /api/wifi/delete` (the firmware has `DELETE /api/wifi/networks`), `POST /api/wifi/ap`, `PUT /management/v1/server/save` (the firmware has `GET /save_settings`). | `data/www/js/app.js:174,180,238` |
| E7 | H | The Status tab expects `sensors[]`, `safe` and `metrics[].safe` but the firmware sends `bme280`/`mlx90614`, `is_safe` and flat `*_safe` flags, so **the UI always shows UNSAFE** with an empty sensor table. | `app.js:47-68` vs `src/SensorManager.cpp:151-161`, `src/SafetyEngine.cpp:261-270` |
| E8 | L | `theme.css:60` references the missing `/images/ascom.png`. There is a stray zero-width space at `theme.css:86`. | |

## F. Code quality

- **Duplication:**
  - The `_device_array/_n_devices` pattern appears in all 3 devices and is unused (`src/*Device.cpp:13,19`), with no bounds check.
  - The jsondata registration is copy-pasted (`src/DomeDevice.cpp:191-200`).
  - The threshold lambdas (`src/main.cpp:149-182`) copy `SettingsManager.cpp:287-304`.
  - The BME and MLX health/reconnect code is identical.
  - The state-name ternaries appear three times.
- **Dead code:** `_putJsondata`, `_serverID`, `AlpacaDiscoveryBuffer`, `allSensorsOk`, `_tempRate`, `SensorReading`, `CircularBuffer::average/at`, `reconfigureI2C`.
- **Encapsulation:** `SafetyEngine::_settings/_sensors` are public and used from `SafetyMonitorDevice`.
- **Unsafe strings:** `strcat` into fixed buffers without bounds; the `respond(int)` declaration does not match its `int32_t` definition.
- **Versions:** the version string lives in 3 places (`include/version.h:2`, `AlpacaHelpers.h:31,34`), and the dome feature shipped without a version bump.
- **Build:** ESPAsyncWebServer comes from unpinned me-no-dev git master (unmaintained), and `CORE_DEBUG_LEVEL=3` is on in release.

## G. Docs & repo hygiene

- **CLAUDE.md:**
  - names the project `AlpacaSafetyMonitor/`; lists `RoofController`, single/dual relay modes and `/api/roof`;
  - says NVS is 24 KB (it is 20 KB) and the theme is "dark";
  - claims only WiFi is stored in NVS;
  - omits the Dome device, `/api/dome` and `/api/wifi/networks`.
- **README.md (2023):** mentions `ESP_WiFiManager`, an external Alpaca library, `pins.h` and the `AlpacaSafetyMonitor.git` repo; says `http://192.168.4.1` (it should be `/setup`); says nothing about the dome, MQTT or OTA.
- **`Instalacion_Alpaca32_Observatorio.md`/.pdf:**
  - §3.4–3.9, §6.7 and §13.1 describe one relay on GPIO4 and `/api/roof`. The code uses motor pins 25/26/27, endstops 32/33 and `/api/dome`.
  - §8/§13.2 omit the Dome device. §9.3 documents unpublished `health` topics and omits `dome/state`.
  - §5.2 promises a captive portal pop-up that won't happen.
  - **Correct:** flash addresses, partition table, I2C 22/21, LED 23, AP SSID.
- **Git:** the index tracks `src/config.h` but the file and all includes are `Config.h`. Builds on a case-sensitive file system fail. The committed content is the same apart from line endings. **Fixed in b0bcc22.**
- **`.gitignore`:**
  - ignores itself;
  - lists libraries that don't exist;
  - misses `*.zip`, `*.bin`, `.claude/settings.local.json` and exported settings JSON (which contains passwords).
- **`alpaca_observatory.zip`** (untracked, 1 MB): a prebuilt flash bundle from Feb 2026, i.e. the **pre-dome** firmware.

---

## H. Proposed roadmap (pick phases)

| Phase | Content | Notes |
|---|---|---|
| **P1 Roof safety** | A1–A12: roof supervisor (level-triggered close, retry), veto metrics, relay polarity and early safe pins, dome task + watchdog, non-blocking WiFi/MQTT, wrap-safe timers, command queue/mutex, RAM-only expiring override | Highest value; bench-test on relays |
| **P2 Alpaca conformance** | B1–B16: real error codes, Connected set/Connect/Disconnect/DeviceState, NotImplemented properties, ValueNotSet, HTTP 400, ArduinoJson responses, UID fix, slewing | Verify with ASCOM ConformU |
| **P3 Settings & security** | D1–D5, E1–E3: validation layer, atomic save + schema version, single source of truth, secrets write-only, optional API key/basic auth, OTA hardening | |
| **P4 Extensibility** | Sensor registry (`SensorBase` with shared health/reconnect; capabilities mapped to ObservingConditions properties), ready for rain, wind and SQM; roof hardware abstraction (relay driver, endstops, park-sensor interlock, local button); generic Alpaca device base + JSON builder, ready for Switch and CoverCalibrator | Prepares the planned features |
| **P5 UI & docs** | E4–E8, fix route mismatches and status JSON; README/CLAUDE.md in English, Spanish guide §3/§5/§6/§8/§9/§13 + regenerated PDF; repo hygiene (G) | |

Recommended order: **G (git case fix) → P1 → P2 → P4 → P3 → P5**. Doing P4 before P3 means the validation layer is written against the new module boundaries.


---

## Status (2026-12-02, after refactor)

Verified against the code at `refactor/v2.1` HEAD `193449c` (plus the uncommitted docs and version bump of phase P5a). **Fixed** = verified in the source, **Partially** = improved but something remains, **Open** = not done. Nothing here has been validated on hardware or with ConformU; "Fixed" means "implemented and, where it is pure logic, covered by native tests".

Commits: `b0bcc22` hygiene, `23c0bf9` platform pin, `4bdc9c3` P1/T1-A roof core, `73560f8` P1/T1-B + T2 roof task / safety / network, `570e9b0` P2 Alpaca, `9e59746` P4 sensors, `193449c` P3 settings/security.

### A. Roof & safety logic

| # | Status | Commit | Notes |
|---|---|---|---|
| A1 | Fixed | 73560f8 | `RoofSupervisor`: level-triggered auto-close, runs at boot, retries after Error (timeout/unknown 3x, overcurrent 1x), alarm |
| A2 | Fixed | 4bdc9c3, 73560f8 | `veto` per metric, `safetycore::aggregate`: an unsafe or invalid veto metric = UNSAFE; default veto = sky temperature |
| A3 | Fixed | 4bdc9c3, 73560f8 | Relay drive removed (H-bridge / gate kit with documented idle levels); `DomeController::begin()` runs first in `setup()` and preloads the idle level before `pinMode`. The real idle level during reset still needs a multimeter check |
| A4 | Fixed | 73560f8 | WiFi/MQTT non-blocking, roof in its own task (core 1, 10 ms), TWDT 5 s subscribed for the roof task only |
| A5 | Fixed | 4bdc9c3 | Wrap-safe `(uint32_t)(now - start)` timers, tests include wrap |
| A6 | Fixed | 4bdc9c3 | Reversal dead-time from the last driven direction |
| A7 | Fixed | 4bdc9c3 | Boot: unknown position -> Error "position unknown" (supervisor closes at once); Open/Closed/Error persisted from `loop()` |
| A8 | Fixed | 4bdc9c3 | `IsSafe` not writable/restorable; `Safety_Monitor_Status` is a read-only state field |
| A9 | Fixed | 4bdc9c3, 570e9b0 | Override RAM-only with expiry (default 1800 s); the `SetSafetyOverride` Action checks the API key when one is set |
| A10 | Partially | 73560f8, 9e59746 | Roof: queue + snapshot; sensors: per-sensor spinlock; verdict: atomics. **Remaining:** `SettingsManager::commit()` copies the whole `Settings` from the AsyncTCP task with no lock while `loop()` reads `safety()` / `hardware()` (torn read possible; values are validated before commit, so the effect is a transient odd threshold, not a crash) |
| A11 | Fixed | 4bdc9c3, 193449c | Central validator: pin capability, cross-section conflicts, timing bounds; `endstop_active_low` flagged reboot-required |
| A12 | Fixed | 4bdc9c3 | Open/Close refused (`Faulted`) while both endstops are active or STOP is held |

### B. ASCOM Alpaca conformance (all in 570e9b0)

| # | Status | Notes |
|---|---|---|
| B1 | Fixed | Plain positive error numbers (0x400.. as ints) |
| B2 | Fixed | `PUT connected` sets; `connect` / `disconnect` / `connecting` added |
| B3 | Fixed | NotConnected enforced by `createCallBack(..., requiresConnection)`; devices start disconnected |
| B4 | Fixed | Interface versions: SafetyMonitor 3, Dome 3, ObservingConditions 2; DeviceState implemented |
| B5 | Fixed | `supportedactions` lists real Actions only; results are strings |
| B6 | Fixed | Table-driven: NotImplemented for unmeasured properties, SensorName honoured, real `timesincelastupdate`, `averageperiod` only 0, `refresh` NotImplemented |
| B7 | Fixed | NaN / no reading -> ValueNotSet; the response builder never emits non-finite numbers |
| B8 | Fixed | Strict parsing, HTTP 400 for missing/invalid parameters |
| B9 | Fixed | `buildResponse` with typed values and full escaping, no fixed buffer |
| B10 | Fixed | Deterministic UUIDs, name/UID not overwritten, buffer 48 |
| B11 | Fixed | `slewing` true while moving, `slaved=false` accepted |
| B12 | Fixed | uint32 ClientTransactionID, atomic server counter |
| B13 | Fixed | `/setup/v1/<type>/<n>/setup` redirect, exact-match `/setup` handler, `/links` correct |
| B14 | Fixed | Server settings loaded in `begin()` before listening |
| B15 | Fixed | Save is PUT/POST only, deferred to `loop()`, atomic tmp + rename |
| B16 | Fixed | 400 inside `/api` and `/management`, 404 elsewhere; `debug` defaults to false |

### C. Sensors & safety maths

| # | Status | Commit | Notes |
|---|---|---|---|
| C1 | Fixed | 73560f8 | Magnus dew point in `SafetyCore`, used by the BME280 |
| C2 | Open | - | Cloud cover is still `100 + 6 x sky temperature` (clamped); now labelled an uncalibrated estimate in the code and README. Needs calibration data |
| C3 | Fixed | 73560f8 | MLX address honoured; `reconfigureI2C()` wired from `loop()` |
| C4 | Fixed | 73560f8, 9e59746 | I2C timeout 50 ms, bus recovery, range checks; the Adafruit re-`begin()` leak question is only addressed by a code comment, not measured |
| C5 | Fixed | 73560f8 | Least squares over real timestamps, NaN-tolerant, separate sky threshold; `_tempRate` kept for diagnostics only |
| C6 | Fixed | 73560f8 | `normalizeThresholds` swaps reversed arm/disarm, reported as `thresholds_swapped` |
| C7 | Fixed | 73560f8 | Per-instance buffer, sum only over filled slots |

### D. Settings & storage (all in 193449c)

| # | Status | Notes |
|---|---|---|
| D1 | Fixed | `SettingsValidator` on every POST, import and boot (sanitiser); 400 with field list |
| D2 | Fixed | Atomic save (tmp, re-read, rename), schema version 2, recovery of tmp/bad files |
| D3 | Fixed | Documented storage model: config.json (settings), NVS (secrets, identity), settings.json (Alpaca names/ports only) |
| D4 | Fixed | Unique ids never imported; pin changes report `reboot_required` |
| D5 | Fixed | Secrets never returned/exported; API key stored as digest |

### E. Network, web UI, security

| # | Status | Commit | Notes |
|---|---|---|---|
| E1 | Partially | 4bdc9c3, 193449c | Optional API key (SHA-256, 429 lockout) on all state-changing routes. **Remaining:** no key by default (open), plain HTTP (key in clear), no CSRF token, and Alpaca device members (open/close/abort) are intentionally unauthenticated |
| E2 | Fixed | 193449c | Magic byte + optional MD5, real error paths, refused while moving, filesystem OTA preserves settings |
| E3 | Fixed | 73560f8, 193449c | WPA2 setup AP (open on migrated devices), captive-portal redirect, periodic retry of stored networks, AP shut down after connect, hostname sanitised for DNS |
| E4 | Partially | 193449c | SSID tables, sensor names and messages use `.text()`. **Remaining unescaped `.html()`** in `data/www/js/app.js`: device tab titles (`dev.DeviceName` in `loadDevices`) and the WiFi status table (`d.ssid`, `d.state`); DeviceName is user-editable and the SSID is chosen by the network operator |
| E5 | Fixed | 73560f8 | LWT + retained, 1024 B buffer, escaped JSON. `publishSensorFailure()` still exists but is never called (dead code) |
| E6 | Fixed | 193449c | UI uses `DELETE /api/wifi/networks`, `/api/wifi/ap`, `PUT /management/v1/server/save` |
| E7 | Fixed | 9e59746, 193449c | Status tab reads `sensors[]`, `is_safe`, `metrics{}` |
| E8 | Fixed | 193449c | No `ascom.png` reference, no stray zero-width space |

### F. Code quality

| Item | Status | Notes |
|---|---|---|
| Duplication | Partially | Device array pattern and BME/MLX health code removed (SensorBase), threshold lambdas replaced by `read/writeSafetyJson`. Roof state-name tables still exist in four places (`main.cpp` `/api/dome`, `DomeDevice::aWriteJson`, `MqttClient::domeStateName`, `DomeController` `statusName`) |
| Dead code | Partially | `_putJsondata`, `_serverID`, `AlpacaDiscoveryBuffer`, `SensorReading` gone; `SensorManager::allSensorsOk()` and `MqttClient::publishSensorFailure()` are unused |
| Encapsulation | Open | `SafetyEngine::_sensors/_settings` are still public and read by `SafetyMonitorDevice::aWriteJson` |
| Unsafe strings | Fixed | `strcat` into fixed buffers gone; typed `respond*` overloads |
| Versions | Fixed | `FW_VERSION` only in `include/version.h` (bumped to 2.1.0); the Alpaca library includes it. The `platformio.ini` header comment still says "v2.0" (comment only) |
| Build | Partially | Platform and all libs pinned, ESPAsyncWebServer replaced by the ESP32Async fork. `CORE_DEBUG_LEVEL=3` is still set in the only firmware env; a bare `pio run` also builds env `native` and fails (use `-e esp32dev`) |

### G. Docs & repo hygiene

| Item | Status | Notes |
|---|---|---|
| CLAUDE.md | Fixed (P5a, uncommitted) | Rewritten to the current architecture |
| README.md | Fixed (P5a, uncommitted) | Rewritten in English: dome, MQTT, OTA, API, security |
| `Instalacion_Alpaca32_Observatorio.md/.pdf` | In progress | Being updated separately; check that sections 3.4-3.9, 6.7, 8, 9.3, 13 and the captive-portal text match the new README |
| Git case issue (`src/config.h`) | Fixed | b0bcc22 |
| `.gitignore` | Fixed | b0bcc22 |
| `alpaca_observatory.zip` | Open | Untracked, 1 MB, Feb 2026 pre-dome binaries: should be deleted (ignored by `*.zip`, so it can never be committed by accident) |

### Open items (remaining work)

1. **Hardware validation:** bench test of both back-ends (idle level during reset/boot, endstop polarity, current sense, supervisor close on a real roof, gate-kit reset behaviour) and **ASCOM ConformU** runs for SafetyMonitor, ObservingConditions and Dome.
2. **E1:** decide whether to require an API key by default, or add HTTPS; Alpaca device members stay open by design.
3. **E4:** escape `DeviceName` and the WiFi status values in `app.js` (or use `.text()`).
4. **A10:** make `SettingsManager::commit()` and its readers consistent (lock or snapshot) so threshold changes cannot be read half-written.
5. **C2:** calibrate or replace the cloud-cover estimate.
6. **F:** unify the roof state-name tables; remove `allSensorsOk()` / `publishSensorFailure()` or use them; make `SafetyEngine` members private; lower `CORE_DEBUG_LEVEL` for release; add `default_envs = esp32dev` so a bare `pio run` works; fix the "v2.0" comment in `platformio.ini`.
7. **G:** finish the Spanish installation guide and regenerate the PDF; delete `alpaca_observatory.zip`.
8. Other observations from the P5a read-through (not in the original review): MQTT `state` is published from the raw engine verdict while Alpaca `IsSafe` uses the supervisor's effective safety (they can differ during boot grace or with stale data); `delay_to_close_s` has no effect on the reported verdict because `TRANSITIONING_TO_UNSAFE` already reports not-safe; `DomeController::clearError()` is not reachable from any route or button (an Error state is cleared by an accepted Close); nothing sets the wall clock (no NTP), so `DeviceState` never carries a `TimeStamp`; `docs/hardware/HARDWARE.md` pointed at `src/Config.h` (the file is `include/Config.h`; corrected).
