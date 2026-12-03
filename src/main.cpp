#include <Arduino.h>
#include "Config.h"
#include "version.h"

#include "SettingsManager.h"
#include "WiFiManager.h"
#include "SensorManager.h"
#include "SafetyEngine.h"
#include "DomeController.h"
#include "MqttClient.h"
#include "OTAHandler.h"
#include "ApiAuth.h"
#include "WebUi.h"

#include "AlpacaServer.h"
#include "SafetyMonitorDevice.h"
#include "ObservingConditionsDevice.h"
#include "DomeDevice.h"

// --- Top-level instances (dependency injection via references) ---
SettingsManager settings;
WiFiManagerCustom wifiManager(settings);
SensorManager sensorManager(settings);
SafetyEngine safetyEngine(sensorManager, settings);
DomeController domeController(settings, safetyEngine);
MqttClient mqttClient(settings);
OTAHandler otaHandler;

AlpacaServer alpacaServer("Alpaca_ESP32");

SafetyMonitorDevice safetyMonitor(safetyEngine, domeController);
ObservingConditionsDevice observingConditions(sensorManager);
DomeDevice dome(domeController);

unsigned long lastUpdate = 0;

using settingscore::ValidationResult;

static void sendError(AsyncWebServerRequest* request, int code, const char* msg)
{
    DynamicJsonDocument d(256);
    d["error"] = msg;
    String out;
    serializeJson(d, out);
    request->send(code, "application/json", out);
}

// HTTP 400 {"error":"validation failed","fields":[{"field":"...","message":"..."}]}
static void sendValidationError(AsyncWebServerRequest* request, const ValidationResult& vr)
{
    DynamicJsonDocument d(3072);
    d["error"] = "validation failed";
    JsonArray fields = d.createNestedArray("fields");
    size_t n = 0;
    for (const auto& e : vr.errors()) {
        if (++n > 24) break;                      // keep the response bounded
        JsonObject f = fields.createNestedObject();
        f["field"] = e.field.c_str();             // vr outlives the serialization below
        f["message"] = e.message.c_str();
    }
    String out;
    serializeJson(d, out);
    request->send(400, "application/json", out);
}

static bool i2cChanged(const HardwareConfig& a, const HardwareConfig& b)
{
    return a.i2c_sda != b.i2c_sda || a.i2c_scl != b.i2c_scl ||
           a.bme280_addr != b.bme280_addr || a.mlx90614_addr != b.mlx90614_addr;
}

// JSON answer of a roof command: HTTP 200 {"success":true,"result":"accepted|noop"} or
// HTTP 409 {"success":false,"result":"<code>","error":"<text>"} (same result codes as Alpaca)
static void sendDomeResult(AsyncWebServerRequest* request, DomeCommandResult res)
{
    bool ok = (res == DomeCommandResult::Accepted || res == DomeCommandResult::NoOp);
    DynamicJsonDocument d(256);
    d["success"] = ok;
    d["result"]  = domeCommandResultName(res);
    const char* msg = domeCommandResultMessage(res);
    if (msg) d["error"] = msg;
    String out;
    serializeJson(d, out);
    request->send(ok ? 200 : 409, "application/json", out);
}

// Effective safety (the value Alpaca IsSafe reports) + a short reason, for MQTT <prefix>/state
static void effectiveSafetyText(const RoofSnapshot& rs, bool& isSafe, const char*& verdict, const char*& reason)
{
    SafetyState st = safetyEngine.state();
    isSafe = (rs.eff == EffSafety::Safe);
    verdict = RoofSupervisor::effName(rs.eff);
    switch (rs.eff) {
        case EffSafety::Safe:
            reason = (st == SafetyState::TransitioningToUnsafe) ? "Safe (close delay running)" : "All metrics safe";
            break;
        case EffSafety::Unknown:
            reason = "Unknown (boot grace or no safety verdict yet)";
            break;
        default:
            if (safetyEngine.isSafe())                    reason = "Unsafe (safety data stale)";
            else if (st == SafetyState::TransitioningToSafe) reason = "Unsafe (open delay running)";
            else if (safetyEngine.noData())               reason = "Unsafe (sensor data missing or invalid)";
            else                                          reason = "Unsafe (safety threshold exceeded)";
            break;
    }
}

// Runs in loop(): the only place that persists roof state and talks to MQTT
static void handleRoofEvent(const RoofEvent& ev)
{
    ShutterStatus st = (ShutterStatus)ev.status;
    switch (ev.type) {
        case RoofEvent::StateChange:
            Serial.printf("# DomeController: state -> %d [%s]\n", (int)ev.status, ev.text);
            mqttClient.publishDomeState((int)ev.status, ev.text);
            // fallthrough: Open/Closed/Error are persisted as boot hint
        case RoofEvent::Persist:
            if ((st == ShutterStatus::Open || st == ShutterStatus::Closed || st == ShutterStatus::Error) &&
                settings.dome().last_state != ev.status) {
                settings.saveDomeStateToNVS(ev.status);
            }
            break;
        case RoofEvent::AlarmRaised:
        case RoofEvent::AlarmCleared:
            Serial.printf("# DomeController: %s\n", ev.text);
            mqttClient.publishDomeState((int)ev.status, ev.text);
            break;
    }
}

void setup()
{
    Serial.begin(115200, SERIAL_8N1);
    Serial.println();
    Serial.print(F("# AlpacaESP32 Safety Monitor v"));
    Serial.println(FW_VERSION);

    // Load configuration (applies defaults first, then loads saved config)
    settings.begin();
    apiAuthInit(&settings);

    // Roof first: the driver outputs get their idle level and the roof task (state machine +
    // supervisor, core 1) starts before WiFi / web server / sensors come up.
    domeController.begin();

    // WiFi: begin() does not block; the connection is established from wifiManager.loop().
    // The web server / Alpaca start regardless of the WiFi state.
    wifiManager.begin();

    // Start ASCOM Alpaca server
    alpacaServer.begin(ALPACA_UDP_PORT, ALPACA_TCP_PORT);
    // The hook answers 401 / 429 itself
    alpacaServer.setAuthHook([](AsyncWebServerRequest* request) { return apiRequireAuth(request); });

    // Register WiFi and OTA endpoints on the web server
    wifiManager.registerEndpoints(alpacaServer.getServerTCP());
    otaHandler.registerEndpoints(alpacaServer.getServerTCP(), []() {
        RoofSnapshot rs = domeController.snapshot();
        return rs.moving || rs.status == ShutterStatus::Opening || rs.status == ShutterStatus::Closing;
    });

    // --- Register REST API endpoints for web UI ---
    AsyncWebServer* srv = alpacaServer.getServerTCP();
    registerWebUi(srv);   // /setup, /js/*, /css/* embedded in the firmware

    // Settings export (no secrets)
    srv->on("/api/settings/export", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!apiRequireAuth(request)) return;
        String json = settings.exportAllAsJson();
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Content-Disposition", "attachment; filename=\"alpaca_settings.json\"");
        request->send(response);
    });

    // Settings import: everything is parsed + validated first; nothing is applied on error.
    // The SPIFFS write happens later from loop() (SettingsManager::service()).
    AsyncCallbackJsonWebHandler* importHandler = new AsyncCallbackJsonWebHandler("/api/settings/import", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        if (!json.is<JsonObject>()) { sendError(request, 400, "expected a JSON object"); return; }
        Settings before = settings.snapshot();
        ImportPlan plan;
        ValidationResult vr;
        if (!settings.parseImport(json.as<JsonObjectConst>(), plan, vr)) {
            sendValidationError(request, vr);
            return;
        }
        settings.applyImport(plan);     // hands the candidate to loop() (timing / I2C / NTP applied there)
        if (plan.wifiPresent) wifiManager.replaceCredentials(plan.wifi, plan.wifiCount);
        bool reboot = SettingsManager::rebootRequired(before, plan.cand);
        request->send(200, "application/json", reboot ? F("{\"success\":true,\"reboot_required\":true}")
                                                      : F("{\"success\":true,\"reboot_required\":false}"));
    });
    srv->addHandler(importHandler);

    // Sensor health
    srv->on("/api/sensors/health", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send(200, "application/json", sensorManager.healthJson());
    });

    // System diagnostics (read-only): heap headroom and uptime
    srv->on("/api/system", HTTP_GET, [](AsyncWebServerRequest *request) {
        char buf[160];
        snprintf(buf, sizeof(buf),
                 "{\"uptime_s\":%lu,\"free_heap\":%u,\"min_free_heap\":%u,\"max_alloc_heap\":%u}",
                 (unsigned long)(millis() / 1000), (unsigned)ESP.getFreeHeap(),
                 (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
        request->send(200, "application/json", buf);
    });

    // Safety state
    srv->on("/api/safety/state", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(1024);
        JsonObject root = doc.to<JsonObject>();
        safetyEngine.statusJson(root);
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Hardware config GET (secrets are never returned, only whether they are set)
    srv->on("/api/hardware", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(1536);
        JsonObject root = doc.to<JsonObject>();
        const Settings cur = settings.snapshot();       // consistent copy (async task)
        SettingsManager::writeHardwareJson(root, cur.hardware);
        root["api_key_set"] = settings.apiKeySet();
        root["ap_password_set"] = (cur.hardware.ap_password[0] != '\0');
        root["time_synced"] = (time(nullptr) > 1700000000);   // wall clock set by NTP
        root["config_recovered"] = settings.configRecovered();
        JsonArray san = root.createNestedArray("config_sanitized");   // invalid stored values replaced at boot
        size_t sn = 0;
        for (const std::string& f : settings.configSanitized()) { if (++sn > 24) break; san.add(f.c_str()); }
        root["schema_version"] = kSettingsSchemaVersion;
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Hardware config POST
    AsyncCallbackJsonWebHandler* hwHandler = new AsyncCallbackJsonWebHandler("/api/hardware", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        if (!json.is<JsonObject>()) { sendError(request, 400, "expected a JSON object"); return; }
        Settings before = settings.snapshot();
        Settings cand = before;
        SecretInput sec;
        ValidationResult vr;
        SettingsManager::readHardwareJson(json.as<JsonObjectConst>(), cand.hardware, &sec, vr);
        SettingsManager::validateCandidate(cand, &sec, vr);
        if (!vr.ok()) { sendValidationError(request, vr); return; }

        settings.commit(cand, &sec);    // applied by loop() (I2C pins, NTP server and timing take effect live)
        bool reboot = SettingsManager::rebootRequired(before, cand);
        request->send(200, "application/json", reboot ? F("{\"success\":true,\"reboot_required\":true}")
                                                      : F("{\"success\":true}"));
    });
    srv->addHandler(hwHandler);

    // Safety thresholds GET
    srv->on("/api/safety", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(1536);
        JsonObject root = doc.to<JsonObject>();
        const Settings cur = settings.snapshot();
        SettingsManager::writeSafetyJson(root, cur.safety);
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Safety thresholds POST
    AsyncCallbackJsonWebHandler* sfHandler = new AsyncCallbackJsonWebHandler("/api/safety", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        if (!json.is<JsonObject>()) { sendError(request, 400, "expected a JSON object"); return; }
        Settings cand = settings.snapshot();
        ValidationResult vr;
        SettingsManager::readSafetyJson(json.as<JsonObjectConst>(), cand.safety, vr);
        SettingsManager::validateCandidate(cand, nullptr, vr);
        if (!vr.ok()) { sendValidationError(request, vr); return; }
        settings.commit(cand);
        request->send(200, "application/json", F("{\"success\":true}"));
    });
    srv->addHandler(sfHandler);

    // Dome config GET (driver, pins, timing, live state)
    srv->on("/api/dome", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(2560);
        JsonObject root = doc.to<JsonObject>();
        const Settings cur = settings.snapshot();
        const DomeConfig& dm = cur.dome;
        SettingsManager::writeDomeJson(root, dm);
        root["unique_id"]          = dm.unique_id;
        // Live state (from the roof task's status snapshot)
        RoofSnapshot rs = domeController.snapshot();
        root["safety_override"]    = rs.overrideActive;   // RAM only
        root["shutter_status"]  = (int)rs.status;
        root["shutter_name"]    = shutterStatusName(rs.status);
        root["shutter_reason"]  = rs.reason;
        root["endstop_open"]    = rs.endstopOpen;
        root["endstop_closed"]  = rs.endstopClosed;
        root["running_driver_type"] = (int)domeController.runningDriverType();
        root["driver_name"]     = domeController.driverName();
        root["driver_fault"]    = (int)rs.fault;
        root["alarm"]           = rs.alarm;
        root["alarm_reason"]    = rs.alarmReason;
        root["error_cause"]     = DomeController::causeName(rs.cause);
        root["effective_safety"] = RoofSupervisor::effName(rs.eff);
        root["safety_age_ms"]   = rs.safetyAgeMs;

        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Roof commands over REST (API key required). Same pre-check and command queue as the Alpaca
    // methods; the result codes are returned as JSON. Registered BEFORE the /api/dome JSON handler
    // (which would otherwise also match the sub-paths).
    srv->on("/api/dome/open", HTTP_POST, [](AsyncWebServerRequest* request) {
        if (!apiRequireAuth(request)) return;
        sendDomeResult(request, domeController.openShutter());
    });
    srv->on("/api/dome/close", HTTP_POST, [](AsyncWebServerRequest* request) {
        if (!apiRequireAuth(request)) return;
        sendDomeResult(request, domeController.closeShutter());
    });
    srv->on("/api/dome/abort", HTTP_POST, [](AsyncWebServerRequest* request) {
        if (!apiRequireAuth(request)) return;
        sendDomeResult(request, domeController.abortSlew());
    });
    // Clears a roof Error: the roof task re-derives the state from the endstops, never drives
    srv->on("/api/dome/clear_error", HTTP_POST, [](AsyncWebServerRequest* request) {
        if (!apiRequireAuth(request)) return;
        sendDomeResult(request, domeController.clearError());
    });

    // Dome config POST
    AsyncCallbackJsonWebHandler* dmHandler = new AsyncCallbackJsonWebHandler("/api/dome",
        [](AsyncWebServerRequest *request, JsonVariant& json) {
            if (!apiRequireAuth(request)) return;
            if (!json.is<JsonObject>()) { sendError(request, 400, "expected a JSON object"); return; }
            JsonObjectConst obj = json.as<JsonObjectConst>();
            Settings before = settings.snapshot();
            Settings cand = before;           // candidate; only committed after validation
            ValidationResult vr;
            SettingsManager::readDomeJson(obj, cand.dome, vr);
            SettingsManager::validateCandidate(cand, nullptr, vr);
            if (!vr.ok()) { sendValidationError(request, vr); return; }

            bool driverChanged = (cand.dome.driver_type != before.dome.driver_type);
            if (driverChanged) {
                if (domeController.snapshot().moving) { sendError(request, 400, "roof must be idle to change driver type"); return; }
                if (!(obj["confirm_driver_change"] | false)) {
                    sendError(request, 400, "confirm_driver_change required to change driver type");
                    return;
                }
            }

            bool reboot_required = SettingsManager::rebootRequired(before, cand);
            settings.commit(cand);

            // Safety override is RAM-only (expires automatically); applied by the roof task
            if (obj.containsKey("safety_override")) {
                bool want = obj["safety_override"] | false;
                if (want != domeController.safetyOverride()) domeController.setSafetyOverride(want);
            }

            // Timing parameters reach the roof task from loop() once the candidate is applied
            // (driver type and pins apply after reboot)

            char resp[64];
            snprintf(resp, sizeof(resp), "{\"success\":true,\"reboot_required\":%s}",
                     reboot_required ? "true" : "false");
            request->send(200, "application/json", resp);
        });
    srv->addHandler(dmHandler);

    // MQTT config GET (the password is never returned)
    srv->on("/api/mqtt", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(512);
        JsonObject root = doc.to<JsonObject>();
        const Settings cur = settings.snapshot();
        const MqttConfig& mq = cur.mqtt;
        SettingsManager::writeMqttJson(root, mq);
        root["password_set"] = (mq.password[0] != '\0');
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // MQTT config POST: "password" absent = unchanged, "" = cleared
    AsyncCallbackJsonWebHandler* mqHandler = new AsyncCallbackJsonWebHandler("/api/mqtt", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        if (!json.is<JsonObject>()) { sendError(request, 400, "expected a JSON object"); return; }
        Settings cand = settings.snapshot();
        ValidationResult vr;
        SettingsManager::readMqttJson(json.as<JsonObjectConst>(), cand.mqtt, vr);
        SettingsManager::validateCandidate(cand, nullptr, vr);
        if (!vr.ok()) { sendValidationError(request, vr); return; }
        settings.commit(cand);
        request->send(200, "application/json", F("{\"success\":true}"));
    });
    srv->addHandler(mqHandler);

    // Initialize sensors with configured I2C pins
    sensorManager.begin();

    // Initialize MQTT (no-op if disabled)
    mqttClient.begin();

    // Register ASCOM devices
    safetyMonitor.begin();
    alpacaServer.addDevice(&safetyMonitor);

    observingConditions.begin();
    alpacaServer.addDevice(&observingConditions);

    dome.begin();
    alpacaServer.addDevice(&dome);

    // Load Alpaca device settings (names, descriptions, ports only)
    alpacaServer.loadSettings();

    Serial.println(F("# Setup complete"));
    lastUpdate = millis();
}

void loop()
{
    // WiFi management (button check, reconnect, DNS in AP mode)
    wifiManager.loop();

    // MQTT keepalive
    mqttClient.loop();

    // Periodic sensor update and safety evaluation
    unsigned long now = millis();

    // Roof task events -> log, NVS persistence, MQTT (all of that must stay out of the roof task)
    RoofEvent ev;
    while (domeController.popEvent(ev)) handleRoofEvent(ev);

    // Settings candidates committed by handlers are applied HERE (loop() is the only writer of the
    // live settings, so loop-context readers never see a torn struct), then side effects follow.
    static bool ntpRefresh = false;
    {
        Settings prev;
        if (settings.applyPending(&prev)) {
            domeController.reloadTimeoutsFromSettings();      // timing: copied to the roof task
            if (i2cChanged(prev.hardware, settings.hardware())) sensorManager.reconfigureI2C();
            if (strcmp(prev.hardware.ntp_server, settings.hardware().ntp_server) != 0) ntpRefresh = true;
        }
    }

    // NTP: once per WiFi connect (and again when the server setting changed). "" = disabled.
    {
        static bool wasConnected = false;
        bool conn = wifiManager.isConnected();
        if (conn && (!wasConnected || ntpRefresh)) {
            const char* ntp = settings.hardware().ntp_server;
            if (ntp[0] != '\0') {
                configTime(0, 0, ntp);
                Serial.printf("# NTP: using %s\n", ntp);
            }
        }
        if (conn) ntpRefresh = false;
        wasConnected = conn;
    }

    // Deferred persistence: handlers only mark a save, the SPIFFS/NVS write happens here.
    // (Not while an OTA image is being written: the filesystem may be unmounted.)
    if (!otaHandler.busy()) {
        settings.service();
        alpacaServer.service();
    }

    // MQTT <prefix>/state = effective safety (what Alpaca IsSafe reports), checked every loop so
    // changes caused by boot grace / stale data are published too; republished after a reconnect.
    {
        static bool havePub = false, lastSafe = false, wasMqtt = false;
        static char lastReason[64] = "";
        bool mqttUp = mqttClient.isConnected();
        RoofSnapshot rs = domeController.snapshot();
        bool eff; const char* verdict; const char* reason;
        effectiveSafetyText(rs, eff, verdict, reason);
        if (mqttUp && (!wasMqtt || !havePub || eff != lastSafe || strcmp(reason, lastReason) != 0)) {
            mqttClient.publishSafetyState(eff, verdict, reason);
            havePub = true;
            lastSafe = eff;
            strlcpy(lastReason, reason, sizeof(lastReason));
        }
        wasMqtt = mqttUp;
    }

    unsigned long interval = settings.hardware().measure_interval_ms;
    if (interval < 3000) interval = 3000; // enforce minimum

    if (now - lastUpdate >= interval) {
        unsigned long deltaMs = now - lastUpdate;
        lastUpdate = now;

        // Read sensors
        sensorManager.update();

        // Evaluate safety
        safetyEngine.update(deltaMs);
        bool safe = safetyEngine.isSafe();

        // Update ASCOM devices (raw engine verdict, diagnostics only)
        safetyMonitor.updateSafetyState(safe);

        // Periodic MQTT sensor publish
        if (settings.mqtt().enabled && mqttClient.isConnected()) {
            static unsigned long lastMqttPublish = 0;
            if (now - lastMqttPublish >= settings.mqtt().publish_interval_ms) {
                mqttClient.publishSensorValues(sensorManager.healthJson().c_str());
                lastMqttPublish = now;
            }
        }
    }

    delay(50);
}
