# Changelog

All notable changes to AlpacaSafetyRoR. Version number: `include/version.h` (`FW_VERSION`).

## 2.1.2 (2026-12-03)

### Changed

- **ObservingConditions reports only the sensors that are present.** A measurement is "implemented" once a sensor that provides it has initialised successfully (at boot or at a later reconnect; it then stays implemented, so a sensor that fails later reports a missing reading instead of disappearing). A sensor absent since boot no longer makes its properties answer "no value has been set" forever: they, `SensorDescription` and `TimeSinceLastUpdate` answer NotImplemented consistently. The ObservingConditions settings form in the Devices tab lists only those measurements.
- **`TimeSinceLastUpdate` returns -1 instead of an error** when no valid reading has ever been received, as the ASCOM specification requires (also for the mandatory empty `SensorName`).

ConformU 4.0 on a bare board (no sensors, roof driver None): SafetyMonitor, ObservingConditions and Dome report 0 errors, 0 warnings and 0 issues; the Alpaca protocol check is clean for all three.

## 2.1.1 (2026-12-03)

### Fixed

- **Truncated web UI in the 2.1.0 bundle.** The 320 KB SPIFFS partition was full: `mkspiffs` silently truncated `setup.html` (the build still reported SUCCESS), so the shipped 2.1.0 bundle had a cut-off UI (Devices, MQTT, OTA and Backup tabs broken).
- **Partial or hanging pages under concurrent requests.** With several simultaneous browser requests, SPIFFS file reads returned short or empty data, so pages loaded partially or hung.
- **Devices tab was empty since v2.0.** `app.js` called the jsonFormer widget with the wrong API. The tab now renders each Alpaca device's settings form (keys starting with `#` are shown read-only) and "Update" sends the edited values.
- **Dome tab "Live Status"** text was dark on dark; it is readable now.
- **Devices tab showed only the SafetyMonitor form.** The device sub-tab container lacked Bootstrap's `tab-content` class, so inactive forms stayed in the layout (invisible) and pushed the ObservingConditions and Dome forms far below the visible area. The three forms also reused the same element ids; ids are now unique per form.
- **Saving a settings tab wiped its form.** Success/error alerts replaced the whole form container (Hardware, Safety, Dome, MQTT, Devices); alerts now go into their own slot above the form.
- ConformU findings (run against a bare board, no sensors, driver None):
  - `IsSafe` threw NotConnected while disconnected; ASCOM requires `False`. It now answers without a connection and returns `False` until connected.
  - Parameter names in PUT bodies are now matched case-sensitively, as the Alpaca spec requires (GET query names stay case-insensitive): a wrongly cased PUT parameter is a 400, a wrongly cased `ClientTransactionID` is ignored.
  - Dome with no driver configured: `CanSetShutter` is now `False` (was `True`), `OpenShutter`/`CloseShutter` return NotImplemented (0x400) instead of InvalidOperation, and `AbortSlew` is a successful no-op (it must never fail). With a driver configured nothing changes.

### Changed

- **The web UI is embedded in the firmware.** It moved from `data/www/` to `web/`. `scripts/web_assets.py` (PlatformIO `extra_scripts = pre:`) gzips every file in `web/` at build time (files already ending in `.gz` are taken as is) and generates `$BUILD_DIR/web_assets/web_assets_data.h`. `src/WebUi.cpp` (`registerWebUi()`, called from `main.cpp`) serves the assets from flash at `/setup`, `/js/*` and `/css/*` with exact path matching, `Content-Encoding: gzip`, an ETag (hash of the content) and `Cache-Control: no-cache` (browsers revalidate with a cheap 304, so after a firmware update the browser never keeps an old UI). Reasons: (a) the truncation above, (b) the concurrency failures above, (c) UI and firmware can no longer get out of sync: one `firmware.bin`, one OTA.
- **SPIFFS no longer holds the web UI**; it only holds `/config.json`, `/settings.json` (and temporary files of atomic saves). It is formatted automatically on first boot if empty or unformatted.
- `pio run -t uploadfs` / `buildfs` are no longer needed for the UI and `spiffs.bin` is no longer part of installation or updates. A full install is bootloader + partitions + boot_app0 + firmware (4 files, no `spiffs.bin` at 0x310000). Updating the firmware (`POST /api/ota/upload` or the OTA tab "Firmware image") updates the UI too. Changes to `web/` require rebuilding and flashing the firmware. `POST /api/ota/fs` still exists (legacy/advanced: replaces the SPIFFS image, config files are kept) but is not needed for UI updates.
- Libraries: `ESP32Async/ESPAsyncWebServer` 3.6.0 -> 3.12.1 and `ESP32Async/AsyncTCP` 3.3.2 -> 3.6.1. The platform stays pinned to `espressif32@6.4.0` (Arduino core 2.0.x, still required). The upgrade also reduced the concurrency failures.
- **Correction:** the 2.1.0 notes said the jsonFormer `eval()` had been removed; that was not actually true. jsonFormer no longer uses `eval()` as of this change.

### Added

- **Web UI in English and Spanish.** An EN/ES switch in the page header; the choice is remembered per browser (default: the browser language). `web/js/i18n.js` holds the Spanish dictionary keyed by the English text, translates the page and dynamically built content, and leaves device-provided values (SSIDs, device names, server messages) untranslated. Untranslated text falls back to English.

- `GET /api/system` (read-only, no API key, diagnostics): `{"uptime_s", "free_heap", "min_free_heap", "max_alloc_heap"}`.

### Security

- ESPAsyncWebServer 3.6.0 is affected by published advisories (CRLF injection, fixed in 3.7.9; CVE-2026-54571 multipart-boundary DoS, fixed in 3.11.1). Upgrading to 3.12.1 fixes both.
- jsonFormer no longer evaluates strings with `eval()`.

## 2.1.0 (unreleased, 2026-12-02)

Large refactor of roof control, safety logic, Alpaca conformance, sensors, settings and network code, driven by the code review in [REVIEW.md](REVIEW.md) (commits b0bcc22..193449c). **Not yet validated on hardware or with ASCOM ConformU.** Re-check wiring and settings before trusting a roof to this version.

### Breaking changes

- **Relay direction drive removed.** The old single/dual-relay roof modes are gone. Roof back-ends are now `driver_type` 1 (BTS7960/IBT-2 H-bridge) or 2 (gate/garage kit, one level input: ON = open, OFF = close). A device without a configured driver (`driver_type` 0, the default) keeps the roof in `Error` ("unconfigured") and touches no pins: choose the driver in the Dome tab after updating. An upgraded device must be reconfigured and re-wired for one of the two back-ends (see [docs/hardware/HARDWARE.md](docs/hardware/HARDWARE.md)).
- **Endstop default polarity changed** to match normally-closed switches to GND with a pull-up: `endstop_active_low = false` (pin HIGH = limit reached, a broken wire also reads "reached"). Set `true` only for NO switches. Verify both endstops in the Dome tab before moving the roof.
- **Device names and IDs.** Default device names are now `AlpacaESP32 <Type>` (previously `<type>-<n>`, dome `RollOff Roof`); UniqueIDs are deterministic UUIDs derived from the unit's MAC, type and number (the Dome keeps its generated NVS identity) and are never overwritten by an import. Clients may see the SafetyMonitor and ObservingConditions as new devices after the update.
- **All Alpaca devices start disconnected.** `Connected` is a real flag now: members other than the always-available common ones return NotConnected (0x407) until the client sets `Connected=true` or calls `Connect`. `PUT connected` sets the value instead of toggling it.
- **Alpaca interface versions:** SafetyMonitor 3, Dome 3, ObservingConditions 2. `IsSafe` is no longer writable or restorable from settings JSON.
- **Settings schema v2 + automatic migration.** `/config.json` carries `schema_version: 2` and no secrets; secrets and identity moved to NVS; `/settings.json` holds only Alpaca names/ports. Existing v1 devices are migrated on first boot (settings, API key and MQTT password are kept). **Downgrading to firmware 2.0.x afterwards is not supported.**
- **Setup AP password.** Fresh devices now start a WPA2 setup AP with password `alpaca-setup` (configurable). Devices migrated from v1 keep an open AP.
- **API key.** Optional `X-Api-Key` authentication for all state-changing REST routes and the Alpaca `jsondata`/save endpoints. With no key set everything stays open. Clients that script the REST API must send the key once one is set. Alpaca device members remain unauthenticated.
- **API changes:** `GET /save_settings` (state change on GET) is now `PUT`/`POST` `/management/v1/server/save` (alias `/save_settings`); `GET /api/mqtt` and settings export no longer return passwords; unknown `/api/` and `/management/` routes answer 400, other unknown URLs 404.
- **Safety semantics:** safety is no longer a plain weighted vote. Veto metrics (default: sky temperature) force UNSAFE when unsafe or invalid; a failed or stale veto sensor means UNSAFE. Alpaca `IsSafe` is now the supervisor's *effective* safety (verdict not older than 30 s).

### Fixes after the documentation pass (P6)

- **Settings consistency:** `SettingsManager::commit()` no longer writes the live settings from the AsyncTCP task. Handlers hand the validated candidate over (spinlock-protected pending slot); `loop()` applies it (`applyPending()`), then reloads the roof timing, reconfigures I2C and refreshes NTP. Handlers read consistent copies (`snapshot()`, which returns the pending candidate if one waits). The API key digest is read/written under the same lock.
- **Safety delays:** `delay_to_close_s` now works as documented (grace period during which the verdict stays SAFE; `0` = immediate; no grace when a veto metric is invalid or all sensors failed). Logic in `lib/SafetyCore` (`TransitionTracker`) with native tests. After a reboot the first valid evaluation initialises the verdict without `delay_to_open_s`, so a night-time reboot no longer closes an open roof once the boot grace ends.
- **MQTT `<prefix>/state`** publishes the effective safety (same as Alpaca `IsSafe`), with `verdict` and `reason`, also for boot-grace / stale-data changes and after reconnects.
- **New REST routes** (API key): `POST /api/dome/open|close|abort|clear_error` with JSON result codes; the Dome tab uses them (Alpaca members return NotConnected for a client that is not connected) and shows a "Clear error" button in the Error state. New Dome Alpaca Action `ClearError` (unauthenticated: it never drives the motor).
- **NTP:** new `hardware.ntp_server` setting (default `pool.ntp.org`, empty = off), configured once per WiFi connect from `loop()`; `GET /api/hardware` reports `time_synced`; Alpaca `DeviceState` now carries a `TimeStamp` once the clock is set.
- **Web UI:** remaining XSS vectors closed (device tab titles, WiFi status, safety table, jsonFormer titles and `eval` of string values); Status tab shows effective safety and verdict (it read the non-existent `safe` key); endstop polarity label corrected; I2C change text corrected (applies live).
- **Cleanups:** removed `SensorManager::allSensorsOk()` and `MqttClient::publishSensorFailure()`; `SafetyEngine::_sensors/_settings` are private (accessors); one `shutterStatusName()` in `lib/RoofCore`; `CORE_DEBUG_LEVEL=1`; `default_envs = esp32dev` (a bare `pio run` builds the firmware).

### Safety

- Veto metrics, `veto` flag per metric in `SafetyThreshold` / `/api/safety`; failed, stale or out-of-range sensor data invalidates a metric.
- Magnus dew point replaces the `T-(100-RH)/5` approximation.
- Trend rules use a least-squares slope over real timestamps; NaN data means "no verdict" (the rule does not fire); separate thresholds for humidity (%RH/min) and sky temperature (degC/min, `sky_trend_threshold`).
- Reversed arm/disarm thresholds are normalised instead of oscillating.
- Roof supervisor: level-triggered auto-close (also at boot), 90 s boot grace, verdicts older than 30 s count as UNSAFE, retries with backoff (timeout/unknown position 3x, overcurrent 1x), alarm beacon + MQTT for unrecoverable faults.
- Safety override is RAM-only, expires (default 1800 s) and needs the API key when one is set.

### Roof

- Hardware-free `RoofStateMachine` and `RoofSupervisor` in `lib/RoofCore`; drivers behind `IRoofDriver` (`HBridgeDriver`, `GateLevelDriver`, `NullRoofDriver`).
- Runs in its own FreeRTOS task (core 1, 10 ms, task watchdog 5 s); commands via a queue, STOP/abort bypass through an atomic flag, status published as a snapshot. NVS, MQTT and logging happen in `loop()` via an event queue.
- Roof outputs are driven to their idle level at the very start of `setup()`, before WiFi, web server and sensors.
- Wrap-safe timers (49.7 day `millis()` rollover), reversal dead-time from the last driven direction, boot hint maps Opening/Closing to "position unknown", Close refused while both endstops are active or STOP is held.
- H-bridge: LEDC PWM ramp, dual current sense (IS pins) with overcurrent threshold and inrush blanking. Gate kit: single level output, no mid-travel stop (the kit closes the roof when the ESP32 resets).
- Endstop plausibility (minimum travel, release time, both endstops, opposite endstop at rest), local OPEN/CLOSE/STOP buttons, pre-move beacon.
- Pin and timing validation for `/api/dome`; changing the driver type needs `confirm_driver_change`, an idle roof and a reboot.

### Alpaca

- Platform 7 conformance work in `lib/AlpacaCore`: ASCOM error numbers (0x400..) instead of COM HRESULTs, typed and fully escaped JSON responses (no 512-byte truncation, NaN becomes ValueNotSet), strict parameter parsing with HTTP 400, uint32 transaction IDs with an atomic server counter.
- Common members: `connected` set/get, `connect`, `disconnect`, `connecting`, `devicestate`, real `supportedactions` (Dome: `SetSafetyOverride`, `GetSafetyOverride`; results are strings), NotConnected enforcement.
- ObservingConditions is table-driven: a property is implemented iff a registered sensor provides it, otherwise NotImplemented (rain, wind, FWHM today); `sensordescription` / `timesincelastupdate` honour `SensorName`; `averageperiod` accepts only 0.
- Dome: `slewing` is true while the shutter moves, `slaved=false` is accepted, correct InvalidOperation messages.
- Setup URLs per spec (`/setup/v1/<type>/<n>/setup`, exact `/setup`), settings saved atomically on request from `loop()`, discovery advertises the real TCP port (server settings are loaded before listening).

### Sensors

- Sensor registry (`SensorManager`, max 8, registration order = priority) with `SensorBase` (shared health/backoff/range check, values cached under a spinlock; no I2C from Alpaca or MQTT readers) and `lib/SensorCore` (measurement table, health tracker, provider selection).
- New optional **TSL2591** sensor (raw registers, non-blocking, step-wise auto-gain): sky brightness (lux) and an uncalibrated SQM estimate (`sqm_offset` setting). Enabled with `tsl2591_enabled` (reboot to apply).
- I2C: bus timeout, bus recovery when SDA is stuck, configurable BME280/MLX90614 addresses are honoured, `reconfigureI2C()` is wired to the settings change.
- Generic `sensors` array in `/api/sensors/health` and MQTT (legacy per-sensor keys kept).

### Settings and security

- Storage model: `/config.json` (v2, atomic tmp + verify + rename), NVS for secrets/identity, `/settings.json` for Alpaca names/ports; all saves happen from `loop()`; a corrupt config is kept as `config.bad.json` and reported.
- `lib/SettingsCore`: central validator for every section plus cross-section pin conflicts, v1 -> v2 migration, boot-time sanitiser, auth throttle. All POSTs and imports validate the whole candidate and answer `400` with the failing fields; nothing is applied on error.
- API key stored as SHA-256; secrets are never returned or exported; HTTP 429 lockout (5 failures in 60 s -> 30 s).
- OTA: real error handling, ESP32 magic byte and optional MD5 checks, refused while the roof moves, filesystem OTA preserves `config.json` and `settings.json`.
- New configurable values: sky trend threshold, stale-data limits, SQM offset, setup AP password.

### Network

- WiFi state machine without blocking waits, backoff, AP fallback that retries stored networks, WPA2 setup AP, AP shuts down after a successful connection, mDNS (underscores in the hostname become `-`).
- Captive-portal probes and `GET /` redirect to `/setup`; `POST /api/wifi/ap` starts the AP.
- MQTT: 1024-byte buffer, 2 s timeouts, reconnect backoff, retained `state`/`dome/state`, last-will `status`, escaped JSON, alarm notifications.

### Web UI

- UI routes fixed (`DELETE /api/wifi/networks`, `/api/wifi/ap`, `PUT /management/v1/server/save`), Status tab renders the generic `sensors` array and the new safety/dome status, API key field (stored in the browser), Dome tab for driver choice, pins, timing, live state and override, Hardware tab for TSL2591, SQM offset, API key and AP password, XSS hardening of scanned SSIDs and sensor names (some `.html()` uses of DeviceName / current SSID remain, see REVIEW.md E4).

### Build, tests and docs

- Platform pinned to `espressif32@6.4.0` (Arduino core 2.0.x); `ESPAsyncWebServer` switched to the maintained ESP32Async fork 3.6.0 with AsyncTCP 3.3.2; all libraries pinned.
- Native unit tests: `pio test -e native`, 170 cases in 6 suites (`test_roof`, `test_supervisor`, `test_safety`, `test_sensors`, `test_alpaca`, `test_settings`).
- `FW_VERSION` is the single version source (`include/version.h`), bumped to 2.1.0; the Alpaca library uses it.
- Documentation: README, CLAUDE.md and docs/DEVELOPER.md rewritten; hardware reference with H-bridge and gate-kit sample circuits (docs/hardware); REVIEW.md with finding status; `Config.h` filename case fixed (the index tracked `src/config.h`), `.gitignore` tidied.

## 2.0.0

Previous release (Safety monitor + ObservingConditions + dome with relay drive). See git history.
