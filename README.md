# AlpacaSafetyRoR

ESP32 firmware that exposes an observatory **roll-off roof** to ASCOM Alpaca clients (N.I.N.A., SGP, TheSkyX, SharpCap, ...) as three devices:

- **SafetyMonitor** - a fail-safe "is it safe to observe?" verdict computed from local weather sensors
- **ObservingConditions** - temperature, humidity, pressure, dew point, sky temperature, cloud cover and (optionally) sky brightness / SQM
- **Dome** (shutter only) - opens and closes the roof through a motor driver or a garage/gate kit, and closes it automatically when conditions turn unsafe

> **Status: not yet validated with roof hardware or sensors.** The logic has 180 native unit tests. On a bare
> ESP32 (no sensors, no roof driver) [ConformU](https://github.com/ASCOMInitiative/ConformU) 4.0 reports
> 0 errors, 0 warnings and 0 issues for SafetyMonitor, ObservingConditions and Dome and a clean Alpaca
> protocol check for all three devices (firmware 2.1.2). Repeat ConformU with the
> sensors and the roof driver connected before relying on it.
> Treat the roof control as experimental and keep a hardware emergency stop and over-travel limits in the circuit.

Version: see `include/version.h` (single source of truth, `FW_VERSION`). History: [CHANGELOG.md](CHANGELOG.md).

## Features

- Alpaca discovery (UDP 32227) and REST API on TCP port 80; ASCOM Platform 7 conformant error numbers, `Connected`/`Connect`/`Disconnect`/`DeviceState`, NotConnected handling, stable per-unit unique IDs
- Safety verdict with per-metric hysteresis, veto metrics, weighted advisory metrics, transition delays and trend rules (humidity rise, sky temperature rise)
- Roof state machine in its own FreeRTOS task (core 1, 10 ms, task watchdog) with a supervisor that closes the roof automatically (level-triggered, with retries and an alarm)
- Two interchangeable roof back-ends: BTS7960/IBT-2 H-bridge (PWM ramp, current sense) or a gate/garage kit with one level input
- Endstop plausibility checks, local OPEN / CLOSE / STOP buttons, pre-move beacon, alarm beacon
- Sensor registry: BME280, MLX90614 and an optional TSL2591 (sky brightness + SQM estimate)
- Web UI (`/setup`) for WiFi, devices, hardware, safety thresholds, dome, MQTT, OTA and backup/restore
- Optional MQTT (retained state, last-will status)
- WiFi with up to 3 stored networks, non-blocking reconnect, WPA2 setup access point, captive-portal redirect, mDNS
- Optional API key (stored as SHA-256) protecting every state-changing REST route, with lockout after repeated failures
- OTA update of firmware and web UI filesystem (refused while the roof moves), settings survive filesystem OTA
- Atomic settings storage with schema version and automatic migration from v1

## Hardware overview

Full reference (GPIO map, power, wiring lists, BOM, safety checklist): **[docs/hardware/HARDWARE.md](docs/hardware/HARDWARE.md)**.

| Variant | Schematic | `driver_type` |
|---|---|---|
| BTS7960 (IBT-2) H-bridge driving a 12 V DC gear motor | [wiring-hbridge.svg](docs/hardware/wiring-hbridge.svg) | 1 (HBridge) |
| Commercial garage/gate kit with one level input | [wiring-gate.svg](docs/hardware/wiring-gate.svg) | 2 (GateLevel) |

![H-bridge wiring (sample circuit)](docs/hardware/wiring-hbridge.svg)

Common to both: ESP32 DevKit V1 (30 pin), NC endstops on GPIO32 (open) / GPIO33 (closed), buttons on GPIO39 (open), GPIO36 (close), GPIO4 (stop, NC), beacon on GPIO13, WiFi LED on GPIO23, I2C on SDA 22 / SCL 21 (BME280 0x76, MLX90614 0x5A, optional TSL2591 0x29). H-bridge: RPWM 25, LPWM 26, EN 27, current sense 34/35. Gate kit: relay on GPIO25 (ON = open, OFF = close). All defaults live in `include/Config.h` and can be changed in the web UI.

These are sample circuits. Verify them against your boards' datasheets; mains wiring is not covered.

## Quick start

Requirements: [PlatformIO](https://platformio.org/) (CLI or VS Code extension) and a USB cable.

1. Clone the repository and open it in PlatformIO.
2. Build and flash the firmware:

   ```
   pio run -t upload
   pio device monitor        # serial console, 115200 baud
   ```

   The web UI (`web/`) is **embedded in the firmware** at build time (`scripts/web_assets.py`), so there is no separate filesystem upload: `uploadfs` / `buildfs` are not needed and `spiffs.bin` is not part of an installation. SPIFFS only holds `/config.json` and `/settings.json` and is formatted automatically on first boot if empty. After changing anything in `web/`, rebuild and flash the firmware. The UI is available in English and Spanish (EN/ES switch in the page header; new texts need an entry in the Spanish dictionary in `web/js/i18n.js`, or they stay in English).

   `pio run` builds the default environment `esp32dev`; the `native` environment only runs the host unit tests (`pio test -e native`).

   The platform is pinned to `espressif32@6.4.0` (Arduino core 2.0.x) in `platformio.ini`; see [docs/DEVELOPER.md](docs/DEVELOPER.md) for why.
3. First boot with no stored WiFi network starts the **setup access point**. Its SSID is the hostname (default `alpaca_esp32`).
   - Fresh devices: the AP is WPA2 with password `alpaca-setup` (change it in the Hardware tab).
   - Devices migrated from firmware v1 keep an **open** AP so existing users are not locked out.
   - A long press (3 s) on the DevKit BOOT button (GPIO0) starts the AP at any time.
4. Connect to the AP and open **http://192.168.4.1/setup** (captive-portal probes and `/` redirect there). Add your WiFi network in the WiFi tab; the device then connects and the AP shuts down about a minute later.
5. Open `http://<device-ip>/setup` (or `http://<hostname>.local/setup`; underscores in the hostname become `-` for mDNS).
6. **Dome tab: choose the driver type** (H-bridge or gate kit), check pins and endstop polarity, save and reboot. Until a driver is chosen, the roof stays in `Error` with cause `unconfigured` and no pins are touched.
7. Verify the endstop readings in the Dome tab by hand before connecting a motor, then follow the safety checklist in HARDWARE.md.
8. In your Alpaca client, discover devices (UDP 32227). If your client cannot discover them, add `http://<device-ip>:80` manually. All three devices start **disconnected**: the client must send `Connected=true`.

Setting an API key (Hardware tab) is recommended; see [Security](#security).

## Safety behaviour

**Verdict (SafetyEngine, evaluated every `measure_interval_ms`, minimum 3 s)**

- Four metrics: ambient temperature, sky temperature, humidity, dew margin (temperature minus dew point, Magnus formula). Each has separate arm/disarm thresholds (hysteresis); reversed thresholds are normalised.
- A metric marked **veto** forces UNSAFE when it is unsafe **or invalid** (sensor failed, stale or out of range). The default veto metric is sky temperature. Non-veto metrics are advisory: they vote with their weights and need a score above 0.5. With no valid data the verdict is UNSAFE.
- Trend rules force UNSAFE on a rapid humidity rise (`trend_threshold`, %RH/min) or sky temperature rise (`sky_trend_threshold`, degC/min), computed by least squares over real timestamps; with too little data the rule does not fire.
- **Delays.** UNSAFE to SAFE waits `delay_to_open_s` (default 1200 s). SAFE to UNSAFE is a grace period: for `delay_to_close_s` seconds after the conditions turn unsafe the reported verdict stays SAFE (a short blip changes nothing, recovery cancels it); `0` = immediate. **No grace without data:** if the cause is a veto metric that became invalid (sensor failed, stale, no data) or every sensor failed, the verdict is UNSAFE immediately. A valid-but-unsafe veto metric follows the delay.
- **After a reboot** the first evaluation with valid data sets the verdict directly (all relevant metrics safe -> SAFE, else UNSAFE) without `delay_to_open_s`; the delays only apply to later transitions. Until then the supervisor's 90 s boot grace applies.

**Supervisor (RoofSupervisor, inside the roof task)**

- **Effective safety** is what Alpaca `IsSafe` reports: SAFE only if the verdict is SAFE and not older than 30 s (`stale_safety_ms`).
- **Boot grace:** for 90 s (`boot_grace_ms`) after boot, while no verdict exists, the effective safety is *unknown* and the supervisor takes no automatic action. After that an absent verdict counts as UNSAFE.
- **Level-triggered auto-close:** while effective safety is not SAFE and the roof is Open or Opening, the supervisor keeps commanding Close (not just on a safe-to-unsafe edge). A roof found open at boot is closed.
- **Errors and retries:** after a failed close (timeout or unknown position) it retries up to `supervisor_max_attempts` (3) with `supervisor_backoff_ms` (60 s) between attempts; an overcurrent fault gets 1 retry; both endstops active, STOP pressed, plausibility faults, other driver faults and an unconfigured roof raise the **alarm** immediately. The alarm blinks the beacon, is published over MQTT (`<prefix>/dome/state`, reason `ALARM: ...`) and is shown in `/api/dome`. It clears when the roof is closed, the conditions become safe, or a manual Close is accepted.
- **Override:** "open despite unsafe" (`SetSafetyOverride` Action or the Dome tab) lives in **RAM only** and expires after `override_expiry_s` (default 1800 s). It is lost on reboot and needs the API key when one is set. While it is active the supervisor does not auto-close.
- **Gate kit:** the kit cannot be stopped mid-travel and **closes the roof whenever the ESP32 resets or loses power** (relay releases). Plan firmware updates accordingly.
- Roof outputs are driven to their idle level in `setup()` before WiFi, web server and sensors start.

## Alpaca devices

All devices answer the common members `connected` (GET/PUT), `connect`, `disconnect`, `connecting`, `description`, `driverinfo`, `driverversion`, `interfaceversion`, `name`, `supportedactions`, `action`, `devicestate`, `commandblind/bool/string` (NotImplemented). Members that need a connection return NotConnected (0x407) until the client connects. Base URL: `/api/v1/<type>/0/<member>`. Setup page: `/setup/v1/<type>/0/setup` (redirects to the matching tab of `/setup`).

| Device | Interface version | Device-specific members | Notes |
|---|---|---|---|
| SafetyMonitor (`safetymonitor/0`) | 3 | `issafe` | Reports the supervisor's effective safety. `devicestate`: `IsSafe` |
| ObservingConditions (`observingconditions/0`) | 2 | `averageperiod` (GET, PUT only 0), `temperature`, `humidity`, `pressure`, `dewpoint`, `skytemperature`, `cloudcover`, `skybrightness`, `skyquality`, `rainrate`, `starfwhm`, `windspeed`, `windgust`, `winddirection`, `sensordescription`, `timesincelastupdate`, `refresh` | A property is implemented iff a sensor providing it has initialised successfully (at boot or a later reconnect); otherwise NotImplemented. `timesincelastupdate` returns -1 when no valid reading was ever received. Today: temperature, humidity, pressure, dew point (BME280), sky temperature, cloud cover (MLX90614); sky brightness and sky quality with the TSL2591 enabled. Rain, wind and FWHM are NotImplemented. No valid reading gives ValueNotSet (0x402). `refresh` is NotImplemented. Cloud cover is an uncalibrated estimate (100 + 6 x sky temperature, clamped), SQM is an uncalibrated estimate |
| Dome (`dome/0`) | 3 | `shutterstatus`, `slewing`, `slaved` (GET, PUT false), `athome`, `atpark`, `azimuth`/`altitude` (NotImplemented), `cansetshutter` (true when a roof driver is configured) and the other `can*` (false), `openshutter`, `closeshutter`, `abortslew`, `slewto*`, `park`, `setpark`, `findhome`, `synctoazimuth` (NotImplemented) | Shutter only. `slewing` is true while Opening/Closing. Refused commands return InvalidOperation (0x40B) with a message (unsafe, faulted, busy, gate kit cannot stop). Without a configured driver `openshutter`/`closeshutter` return NotImplemented and `abortslew` succeeds as a no-op. `abortslew` is NotSupported on the gate kit. `devicestate`: `ShutterStatus`, `Slewing`, `AtHome`, `AtPark` |

Custom Actions (Dome): `SetSafetyOverride` (parameter `true`/`false`, API key required when set), `GetSafetyOverride` and `ClearError` (re-derives the roof state from the endstops, can never drive the motor, therefore unauthenticated like OpenShutter/CloseShutter; returns the result code as string). Results are strings.

`ShutterStatus`: 0 Open, 1 Closed, 2 Opening, 3 Closing, 4 Error.

Device names default to `AlpacaESP32 <Type>` (editable in the Devices tab; saved in `/settings.json`). Unique IDs are deterministic per unit and never overwritten by an import (the Dome ID is generated once and stored in NVS). Unknown `/api/` and `/management/` routes answer HTTP 400, other unknown URLs 404.

## REST API

Auth column: **yes** means the route requires the API key *when one is set*. With no key set every route is open. Key: header `X-Api-Key: <key>` (or `apikey` query/form parameter).

Alpaca management and device routes:

| Route | Method | Auth | Purpose |
|---|---|---|---|
| `/management/apiversions` | GET | no | `[1]` |
| `/management/v1/description` | GET | no | Server name, manufacturer, version, location |
| `/management/v1/configureddevices` | GET | no | Device list |
| `/api/v1/<type>/0/<member>` | GET / PUT | no (see note) | Alpaca members; `action` `SetSafetyOverride` checks the key |
| `/api/v1/<type>/0/jsondata` | GET | no | Device settings form data (names, live state) |
| `/api/v1/<type>/0/jsondata` | POST | yes | Device name / description |
| `/setup/v1/<type>/0/setup` | GET | no | Redirect to the setup UI tab |
| `/jsondata` | GET | no | Alpaca server name / location / ports |
| `/jsondata` | POST | yes | Set server name / location / ports (ports apply after reboot) |
| `/links` | GET | no | Server and device setup URLs |
| `/management/v1/server/save` | PUT, POST | yes | Persist Alpaca names/ports (`/settings.json`, written from `loop()`) |
| `/save_settings` | PUT, POST | yes | Alias of the above |
| `/settings.json` | GET | no | Static file: Alpaca names/ports only, no secrets |

Application routes (web UI):

| Route | Method | Auth | Purpose |
|---|---|---|---|
| `/` | GET | no | Redirect to `/setup` |
| `/setup` | GET | no | Web UI (static `/js`, `/css`) |
| `/generate_204`, `/hotspot-detect.html`, `/connecttest.txt`, `/ncsi.txt` | GET | no | Captive-portal probes: redirect to setup in AP mode, 404 otherwise |
| `/api/hardware` | GET | no | I2C, TSL2591, hostname, `ntp_server`, interval, SQM offset; `time_synced`, `api_key_set`, `ap_password_set`, `config_recovered`, `config_sanitized`, `schema_version` (no secrets) |
| `/api/hardware` | POST | yes | Update hardware settings (incl. `ntp_server`: hostname/IP, `""` = NTP off, default `pool.ntp.org`); `api_key` (`""` clears), `ap_password` |
| `/api/safety` | GET | no | Thresholds, weights, veto flags, delays, trend and stale settings |
| `/api/safety` | POST | yes | Update safety settings |
| `/api/safety/state` | GET | no | Verdict, per-metric status, trends, timers |
| `/api/dome` | GET | no | Driver, pins, timing, live state (status, endstops, alarm, effective safety, ...) |
| `/api/dome` | POST | yes | Update dome settings; `safety_override`; changing `driver_type` needs `confirm_driver_change` and an idle roof; pins/driver apply after reboot |
| `/api/dome/open`, `/api/dome/close`, `/api/dome/abort` | POST | yes | Roof commands through the same pre-check and queue as Alpaca. 200 `{"success":true,"result":"accepted"\|"noop"}`, 409 `{"success":false,"result":"blocked_by_safety\|hardware_not_configured\|busy\|not_supported\|faulted","error":"..."}` |
| `/api/dome/clear_error` | POST | yes | Clears a roof Error (state re-derived from the endstops, never moves the roof); same JSON answer |
| `/api/mqtt` | GET | no | MQTT settings (`password_set`, no password) |
| `/api/mqtt` | POST | yes | Update MQTT settings (`password` absent = unchanged, `""` = cleared) |
| `/api/sensors/health` | GET | no | Sensor health and values (`sensors[]` array plus legacy keys) |
| `/api/settings/export` | GET | yes | Settings backup (no secrets, no identity) |
| `/api/settings/import` | POST | yes | Restore settings (validated as a whole; unique IDs never imported) |
| `/api/wifi/scan` | GET | no | Async scan |
| `/api/wifi/status` | GET | no | State, SSID, IP, RSSI, hostname |
| `/api/wifi/networks` | GET | no | Stored networks (no passwords) |
| `/api/wifi/networks` | POST | yes | Replace the stored network list |
| `/api/wifi/networks` | DELETE | yes | Remove a network by `ssid` |
| `/api/wifi/connect` | POST | yes | Connect to a network |
| `/api/wifi/ap` | POST | yes | Start the setup AP |
| `/api/ota/version` | GET | no | `{"version": ...}` |
| `/api/ota/upload` | POST | yes | Firmware image (multipart upload) |
| `/api/ota/fs` | POST | yes | Legacy/advanced: replaces the SPIFFS image (config files are kept). Not needed for UI updates |
| `/api/system` | GET | no | Diagnostics: `uptime_s`, `free_heap`, `min_free_heap`, `max_alloc_heap` |

Errors: `400 {"error":"validation failed","fields":[{"field":"safety.sky_temp.weight","message":"..."}]}` (nothing is applied), `401 {"error":"api key required"}`, `429` with `Retry-After` after repeated wrong keys (5 failures in 60 s lock authentication for 30 s).

Note: the Alpaca device members (`openshutter`, `closeshutter`, ...) are **not** authenticated, because Alpaca clients do not send a key. See Security.

## MQTT

Optional (MQTT tab: broker, port, username, password, topic prefix, publish interval). Default prefix `observatory/safety`, default interval 30 s. Buffer 1024 bytes, 2 s socket timeouts, reconnect backoff 5 s to 60 s, no blocking while WiFi is down.

| Topic | Retained | Payload |
|---|---|---|
| `<prefix>/status` | yes | `online` on connect; `offline` is the **last will** |
| `<prefix>/state` | yes | `{"isSafe":true,"verdict":"safe","reason":"..."}`: the supervisor's **effective** safety, the same value Alpaca `IsSafe` reports (verdict `safe`/`unsafe`/`unknown`; unknown = boot grace or no verdict yet, `isSafe` false). Published on every change including boot grace end and stale data, and again after an MQTT reconnect |
| `<prefix>/sensors` | no | Sensor health JSON (same as `/api/sensors/health`), every publish interval |
| `<prefix>/dome/state` | yes | `{"state":1,"name":"Closed","reason":"..."}` on every roof state change and on alarm raised/cleared (reason `ALARM: ...`) |

All strings are JSON-escaped. Credentials are stored in NVS, not in the exported settings.

## Security

- **API key** (Hardware tab or `api_key` in `POST /api/hardware`, at most 32 printable characters): only its SHA-256 digest is stored (NVS). Secrets (API key, MQTT password, WiFi passwords, AP password) are never returned by any GET and never exported.
- With **no key set all routes are open** (the default on a fresh device) - set one before exposing the device beyond a trusted network. The key travels in clear text over HTTP; there is no TLS. Use a dedicated observatory network.
- **Protected** (when a key is set): every POST/DELETE of settings, import/export, WiFi changes, OTA, Alpaca `jsondata` POST and settings save, and the `SetSafetyOverride` Action.
- **Exempt:** all GET status routes (no secrets in them), the static UI, discovery and management, and the Alpaca device members including `openshutter` / `closeshutter` / `abortslew` and `connected`. Alpaca clients (N.I.N.A., etc.) cannot send a custom header, and `closeshutter` / `abortslew` must always work. Consequence: anyone on the network can open or close the roof when conditions are safe; opening while unsafe is refused unless the (authenticated, expiring) override is active. Protect the network accordingly.
- The setup AP is WPA2 (`alpaca-setup`) on fresh devices; open on migrated devices. Change it in the Hardware tab.
- The web UI inserts device-supplied text with jQuery `.text()` or escapes it before building markup (see REVIEW.md E4).

## OTA updates

OTA tab of the web UI, or from the command line:

```
curl -H "X-Api-Key: <key>" -F "file=@.pio/build/esp32dev/firmware.bin" http://<ip>/api/ota/upload
```

The web UI is part of `firmware.bin`, so a firmware OTA updates the UI too. A separate filesystem image is not needed. The legacy endpoint `POST /api/ota/fs` (OTA tab "Filesystem image") still exists for advanced use: it replaces the SPIFFS image and keeps `/config.json` and `/settings.json`.

Firmware images must start with the ESP32 magic byte 0xE9; an optional `X-Update-MD5` header (32 hex characters) is verified. Updates are refused (HTTP 409) while the roof is moving or another update runs. On a (legacy) filesystem update `/config.json` and `/settings.json` are saved and restored. The device reboots after a successful upload. A gate-kit roof **closes on that reboot**. The partition table has two 1.5 MB app slots, 320 KB SPIFFS and 20 KB NVS (`partitions.csv`).

## Tests

Pure logic is tested on the host (no hardware, MinGW/gcc, C++14):

```
pio test -e native
```

Suites (180 test cases, all passing): `test_roof` (state machine), `test_supervisor` (supervisor rules, command pre-checks), `test_safety` (Magnus dew point, veto aggregation, thresholds, trend), `test_sensors` (measurement table, health tracker, provider selection, SQM), `test_alpaca` (error numbers, response builder, parameter parsing, DeviceState, UUIDs), `test_settings` (validator, pin conflicts, v1 to v2 migration, sanitiser, auth throttle). Hardware-facing code (drivers, `SettingsManager`, web handlers) is not covered by native tests.

## Project structure

```
AlpacaSafetyRoR/
├── platformio.ini            # env esp32dev (pinned platform + libs), env native (tests)
├── partitions.csv            # dual OTA + 320 KB SPIFFS (config only) + 20 KB NVS
├── include/
│   ├── Config.h              # all compile-time defaults (GPIOs, timing, thresholds)
│   └── version.h             # FW_VERSION, single version source
├── lib/                      # pure C++14 cores (native tested) + Alpaca server
│   ├── RoofCore/             # RoofStateMachine, RoofSupervisor, IRoofDriver, IRoofIO, snapshot/types
│   ├── SafetyCore/           # dew point, veto aggregation, hysteresis, trend
│   ├── SensorCore/           # Measurement table, health tracker, provider selection, SQM
│   ├── SettingsCore/         # types, validator, v1->v2 migration, sanitiser, auth throttle
│   ├── AlpacaCore/           # response builder, error numbers, parameter parsing, DeviceState
│   └── AlpacaServerESP32/    # Async HTTP + UDP discovery, AlpacaDevice base, Dome/SafetyMonitor/ObservingConditions bases
├── src/                      # Arduino/ESP32 layer
│   ├── main.cpp              # wiring, REST routes, main loop
│   ├── DomeController.*      # roof task, queues, snapshot; HBridgeDriver, GateLevelDriver, NullRoofDriver, ArduinoRoofIO
│   ├── SafetyEngine.*        # metrics, hysteresis, trends, snapshot
│   ├── SensorManager.*, SensorBase.*, ISensor.h, BME280Sensor.*, MLX90614Sensor.*, TSL2591Sensor.*
│   ├── SettingsManager.*     # config.json, NVS, import/export, candidate/commit
│   ├── WiFiManager.*, MqttClient.*, OTAHandler.*, ApiAuth.*
│   ├── WebUi.*               # serves the embedded web UI (gzip, ETag, no-cache)
│   └── DomeDevice.*, SafetyMonitorDevice.*, ObservingConditionsDevice.*   # Alpaca device implementations
├── web/                      # web UI sources (setup.html, js/app.js, css/theme.css, gzipped jQuery/Bootstrap), embedded in the firmware
├── scripts/web_assets.py     # PlatformIO pre-script: gzips web/ and generates the embedded-assets header
├── test/                     # Unity suites: test_roof, test_supervisor, test_safety, test_sensors, test_alpaca, test_settings
└── docs/
    ├── DEVELOPER.md          # architecture, how to add a sensor / device / roof driver
    └── hardware/             # HARDWARE.md, wiring-hbridge.svg, wiring-gate.svg
```

Other files: [CHANGELOG.md](CHANGELOG.md), [REVIEW.md](REVIEW.md) (code review and status of each finding), `CLAUDE.md` (guidance for Claude Code), `Instalacion_Alpaca32_Observatorio.md/.pdf` (installation guide in Spanish).

## Contributing and licence

See [docs/DEVELOPER.md](docs/DEVELOPER.md). There is no licence file in this repository yet. The Alpaca server library started from `AlpacaServerESP32` by Njaal Brekke and @agnuca.
