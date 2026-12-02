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
#include "PinValidation.h"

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
bool previousSafe = false;

void setup()
{
    Serial.begin(115200, SERIAL_8N1);
    Serial.println();
    Serial.print(F("# AlpacaESP32 Safety Monitor v"));
    Serial.println(FW_VERSION);

    // Load configuration (applies defaults first, then loads saved config)
    settings.begin();
    apiAuthInit(&settings);

    // Connect to WiFi (tries stored networks, falls back to captive portal)
    wifiManager.begin();

    // Wait for WiFi connection or AP mode (max 30s)
    unsigned long wifiStart = millis();
    while (!wifiManager.isConnected() &&
           wifiManager.getState() != WiFiState::AP_MODE &&
           millis() - wifiStart < 30000) {
        wifiManager.loop();
        delay(100);
    }

    if (wifiManager.isConnected()) {
        Serial.print(F("# Connected - IP: "));
        Serial.println(WiFi.localIP());
    } else {
        Serial.println(F("# Running in AP mode for configuration"));
    }

    // Start ASCOM Alpaca server
    alpacaServer.begin(ALPACA_UDP_PORT, ALPACA_TCP_PORT);
    alpacaServer.setAuthHook([](AsyncWebServerRequest* request) { return apiAuthorized(request); });

    // Register WiFi and OTA endpoints on the web server
    wifiManager.registerEndpoints(alpacaServer.getServerTCP());
    otaHandler.registerEndpoints(alpacaServer.getServerTCP());

    // --- Register REST API endpoints for web UI ---
    AsyncWebServer* srv = alpacaServer.getServerTCP();

    // Settings export/import
    srv->on("/api/settings/export", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!apiRequireAuth(request)) return;
        String json = settings.exportAllAsJson();
        AsyncWebServerResponse *response = request->beginResponse(200, "application/json", json);
        response->addHeader("Content-Disposition", "attachment; filename=\"alpaca_settings.json\"");
        request->send(response);
    });

    AsyncCallbackJsonWebHandler* importHandler = new AsyncCallbackJsonWebHandler("/api/settings/import", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        String jsonStr;
        serializeJson(json, jsonStr);
        if (settings.importFromJson(jsonStr)) {
            request->send(200, "application/json", F("{\"success\":true}"));
        } else {
            request->send(400, "application/json", F("{\"success\":false,\"error\":\"Invalid config\"}"));
        }
    });
    srv->addHandler(importHandler);

    // Sensor health
    srv->on("/api/sensors/health", HTTP_GET, [](AsyncWebServerRequest *request) {
        request->send(200, "application/json", sensorManager.healthJson());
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

    // Hardware config GET
    srv->on("/api/hardware", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(512);
        JsonObject root = doc.to<JsonObject>();
        const HardwareConfig& hw = settings.hardware();
        root["hostname"] = hw.hostname;
        root["i2c_sda"] = hw.i2c_sda;
        root["i2c_scl"] = hw.i2c_scl;
        root["bme280_addr"] = hw.bme280_addr;
        root["mlx90614_addr"] = hw.mlx90614_addr;
        root["wifi_led_pin"] = hw.wifi_led_pin;
        root["measure_interval_ms"] = hw.measure_interval_ms;
        root["api_key_set"] = (hw.api_key[0] != '\0');   // never expose the key itself
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Hardware config POST
    AsyncCallbackJsonWebHandler* hwHandler = new AsyncCallbackJsonWebHandler("/api/hardware", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        HardwareConfig& hw = settings.hardware();
        JsonObject obj = json.as<JsonObject>();
        if (obj.containsKey("api_key")) {
            const char* k = obj["api_key"] | "";
            if (strlen(k) > sizeof(hw.api_key) - 1) {
                request->send(400, "application/json", F("{\"error\":\"api_key too long (max 32)\"}"));
                return;
            }
            strlcpy(hw.api_key, k, sizeof(hw.api_key));   // "" clears
        }
        const char* h = obj["hostname"];
        if (h) strlcpy(hw.hostname, h, sizeof(hw.hostname));
        hw.i2c_sda = obj["i2c_sda"] | hw.i2c_sda;
        hw.i2c_scl = obj["i2c_scl"] | hw.i2c_scl;
        hw.bme280_addr = obj["bme280_addr"] | hw.bme280_addr;
        hw.mlx90614_addr = obj["mlx90614_addr"] | hw.mlx90614_addr;
        hw.wifi_led_pin = obj["wifi_led_pin"] | hw.wifi_led_pin;
        hw.measure_interval_ms = obj["measure_interval_ms"] | hw.measure_interval_ms;
        settings.saveSettings();
        request->send(200, "application/json", F("{\"success\":true}"));
    });
    srv->addHandler(hwHandler);

    // Safety thresholds GET
    srv->on("/api/safety", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(1536);
        JsonObject root = doc.to<JsonObject>();
        const SafetyConfig& sf = settings.safety();

        auto writeThreshold = [](JsonObject& parent, const char* name, const SafetyThreshold& t) {
            JsonObject obj = parent.createNestedObject(name);
            obj["arm"] = t.arm_value;
            obj["disarm"] = t.disarm_value;
            obj["weight"] = t.weight;
            obj["enabled"] = t.enabled;
            obj["veto"] = t.veto;
        };
        writeThreshold(root, "temperature", sf.temperature);
        writeThreshold(root, "sky_temp", sf.sky_temp);
        writeThreshold(root, "humidity", sf.humidity);
        writeThreshold(root, "dew_margin", sf.dew_margin);
        root["delay_to_open_s"] = sf.delay_to_open_s;
        root["delay_to_close_s"] = sf.delay_to_close_s;
        root["trend_window_s"] = sf.trend_window_s;
        root["trend_threshold"] = sf.trend_threshold;

        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Safety thresholds POST
    AsyncCallbackJsonWebHandler* sfHandler = new AsyncCallbackJsonWebHandler("/api/safety", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        SafetyConfig& sf = settings.safety();
        JsonObject obj = json.as<JsonObject>();

        auto readThreshold = [](JsonObject& parent, const char* name, SafetyThreshold& t) {
            if (JsonObject th = parent[name]) {
                t.arm_value = th["arm"] | t.arm_value;
                t.disarm_value = th["disarm"] | t.disarm_value;
                t.weight = th["weight"] | t.weight;
                t.enabled = th["enabled"] | t.enabled;
                t.veto = th["veto"] | t.veto;
            }
        };
        readThreshold(obj, "temperature", sf.temperature);
        readThreshold(obj, "sky_temp", sf.sky_temp);
        readThreshold(obj, "humidity", sf.humidity);
        readThreshold(obj, "dew_margin", sf.dew_margin);
        sf.delay_to_open_s = obj["delay_to_open_s"] | sf.delay_to_open_s;
        sf.delay_to_close_s = obj["delay_to_close_s"] | sf.delay_to_close_s;
        sf.trend_window_s = obj["trend_window_s"] | sf.trend_window_s;
        sf.trend_threshold = obj["trend_threshold"] | sf.trend_threshold;
        settings.saveSettings();
        request->send(200, "application/json", F("{\"success\":true}"));
    });
    srv->addHandler(sfHandler);

    // Dome config GET (driver, pins, timing, live state)
    srv->on("/api/dome", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(2048);
        JsonObject root = doc.to<JsonObject>();
        const DomeConfig& dm = settings.dome();
        root["driver_type"]        = dm.driver_type;
        root["endstop_open_pin"]   = dm.endstop_open_pin;
        root["endstop_close_pin"]  = dm.endstop_close_pin;
        root["endstop_active_low"] = dm.endstop_active_low;
        root["hb_rpwm_pin"]        = dm.hb_rpwm_pin;
        root["hb_lpwm_pin"]        = dm.hb_lpwm_pin;
        root["hb_en_pin"]          = dm.hb_en_pin;
        root["hb_is_r_pin"]        = dm.hb_is_r_pin;
        root["hb_is_l_pin"]        = dm.hb_is_l_pin;
        root["hb_pwm_freq"]        = dm.hb_pwm_freq;
        root["hb_ramp_ms"]         = dm.hb_ramp_ms;
        root["hb_max_duty_pct"]    = dm.hb_max_duty_pct;
        root["hb_overcurrent_raw"] = dm.hb_overcurrent_raw;
        root["hb_blanking_ms"]     = dm.hb_blanking_ms;
        root["gate_pin"]           = dm.gate_pin;
        root["gate_active_low"]    = dm.gate_active_low;
        root["button_open_pin"]    = dm.button_open_pin;
        root["button_close_pin"]   = dm.button_close_pin;
        root["button_stop_pin"]    = dm.button_stop_pin;
        root["beacon_pin"]         = dm.beacon_pin;
        root["beacon_active_high"] = dm.beacon_active_high;
        root["move_timeout_ms"]    = dm.move_timeout_ms;
        root["reversal_ms"]        = dm.reversal_ms;
        root["debounce_ms"]        = dm.debounce_ms;
        root["retry_pause_ms"]     = dm.retry_pause_ms;
        root["prewarn_ms"]         = dm.prewarn_ms;
        root["min_travel_ms"]      = dm.min_travel_ms;
        root["endstop_release_ms"] = dm.endstop_release_ms;
        root["override_expiry_s"]  = dm.override_expiry_s;
        root["safety_override"]    = domeController.safetyOverride();   // RAM only
        root["unique_id"]          = dm.unique_id;
        // Live state
        int s = (int)domeController.shutterStatus();
        const char* names[] = {"Open","Closed","Opening","Closing","Error"};
        root["shutter_status"]  = s;
        root["shutter_name"]    = (s >= 0 && s <= 4) ? names[s] : "Unknown";
        root["shutter_reason"]  = domeController.lastReason();
        root["endstop_open"]    = domeController.endstopOpen();
        root["endstop_closed"]  = domeController.endstopClosed();
        root["running_driver_type"] = (int)domeController.runningDriverType();
        root["driver_name"]     = domeController.driverName();
        root["driver_fault"]    = (int)domeController.driverFault();

        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // Dome config POST
    AsyncCallbackJsonWebHandler* dmHandler = new AsyncCallbackJsonWebHandler("/api/dome",
        [](AsyncWebServerRequest *request, JsonVariant& json) {
            if (!apiRequireAuth(request)) return;
            DomeConfig& dm = settings.dome();
            JsonObject obj = json.as<JsonObject>();
            DomeConfig nc = dm;   // candidate; only committed after validation

            auto bad = [request](const char* msg) {
                DynamicJsonDocument d(256);
                d["error"] = msg;
                String out;
                serializeJson(d, out);
                request->send(400, "application/json", out);
            };

            bool driverChanged = false;
            if (obj.containsKey("driver_type")) {
                int v = obj["driver_type"] | -1;
                if (v < 0 || v > 2) { bad("invalid driver_type"); return; }
                nc.driver_type = (uint8_t)v;
                driverChanged = (nc.driver_type != dm.driver_type);
            }
            if (driverChanged) {
                if (domeController.isMoving()) { bad("roof must be idle to change driver type"); return; }
                if (!(obj["confirm_driver_change"] | false)) {
                    bad("confirm_driver_change required to change driver type");
                    return;
                }
            }

            nc.endstop_open_pin   = obj["endstop_open_pin"]   | nc.endstop_open_pin;
            nc.endstop_close_pin  = obj["endstop_close_pin"]  | nc.endstop_close_pin;
            nc.endstop_active_low = obj["endstop_active_low"] | nc.endstop_active_low;
            nc.hb_rpwm_pin        = obj["hb_rpwm_pin"]        | nc.hb_rpwm_pin;
            nc.hb_lpwm_pin        = obj["hb_lpwm_pin"]        | nc.hb_lpwm_pin;
            nc.hb_en_pin          = obj["hb_en_pin"]          | nc.hb_en_pin;
            nc.hb_is_r_pin        = obj["hb_is_r_pin"]        | nc.hb_is_r_pin;
            nc.hb_is_l_pin        = obj["hb_is_l_pin"]        | nc.hb_is_l_pin;
            nc.hb_pwm_freq        = obj["hb_pwm_freq"]        | nc.hb_pwm_freq;
            nc.hb_ramp_ms         = obj["hb_ramp_ms"]         | nc.hb_ramp_ms;
            nc.hb_max_duty_pct    = obj["hb_max_duty_pct"]    | nc.hb_max_duty_pct;
            nc.hb_overcurrent_raw = obj["hb_overcurrent_raw"] | nc.hb_overcurrent_raw;
            nc.hb_blanking_ms     = obj["hb_blanking_ms"]     | nc.hb_blanking_ms;
            nc.gate_pin           = obj["gate_pin"]           | nc.gate_pin;
            nc.gate_active_low    = obj["gate_active_low"]    | nc.gate_active_low;
            nc.button_open_pin    = obj["button_open_pin"]    | nc.button_open_pin;
            nc.button_close_pin   = obj["button_close_pin"]   | nc.button_close_pin;
            nc.button_stop_pin    = obj["button_stop_pin"]    | nc.button_stop_pin;
            nc.beacon_pin         = obj["beacon_pin"]         | nc.beacon_pin;
            nc.beacon_active_high = obj["beacon_active_high"] | nc.beacon_active_high;
            nc.move_timeout_ms    = obj["move_timeout_ms"]    | nc.move_timeout_ms;
            nc.reversal_ms        = obj["reversal_ms"]        | nc.reversal_ms;
            nc.debounce_ms        = obj["debounce_ms"]        | nc.debounce_ms;
            nc.retry_pause_ms     = obj["retry_pause_ms"]     | nc.retry_pause_ms;
            nc.prewarn_ms         = obj["prewarn_ms"]         | nc.prewarn_ms;
            nc.min_travel_ms      = obj["min_travel_ms"]      | nc.min_travel_ms;
            nc.endstop_release_ms = obj["endstop_release_ms"] | nc.endstop_release_ms;
            nc.override_expiry_s  = obj["override_expiry_s"]  | nc.override_expiry_s;

            char verr[96];
            if (!validateDomeConfig(nc, settings.hardware(), verr, sizeof(verr))) {
                bad(verr);
                return;
            }

            // Anything except the timing parameters needs a reboot to take effect
            bool reboot_required = driverChanged ||
                nc.endstop_open_pin != dm.endstop_open_pin || nc.endstop_close_pin != dm.endstop_close_pin ||
                nc.endstop_active_low != dm.endstop_active_low ||
                nc.hb_rpwm_pin != dm.hb_rpwm_pin || nc.hb_lpwm_pin != dm.hb_lpwm_pin ||
                nc.hb_en_pin != dm.hb_en_pin || nc.hb_is_r_pin != dm.hb_is_r_pin ||
                nc.hb_is_l_pin != dm.hb_is_l_pin || nc.hb_pwm_freq != dm.hb_pwm_freq ||
                nc.hb_ramp_ms != dm.hb_ramp_ms || nc.hb_max_duty_pct != dm.hb_max_duty_pct ||
                nc.hb_overcurrent_raw != dm.hb_overcurrent_raw || nc.hb_blanking_ms != dm.hb_blanking_ms ||
                nc.gate_pin != dm.gate_pin || nc.gate_active_low != dm.gate_active_low ||
                nc.button_open_pin != dm.button_open_pin || nc.button_close_pin != dm.button_close_pin ||
                nc.button_stop_pin != dm.button_stop_pin || nc.beacon_pin != dm.beacon_pin ||
                nc.beacon_active_high != dm.beacon_active_high;

            dm = nc;
            settings.saveDomeToNVS();

            // Safety override is RAM-only (expires automatically)
            if (obj.containsKey("safety_override")) {
                domeController.setSafetyOverride(obj["safety_override"] | false);
            }

            // Hot-reload timing parameters (driver type and pins apply after reboot)
            domeController.reloadTimeoutsFromSettings();

            char resp[64];
            snprintf(resp, sizeof(resp), "{\"success\":true,\"reboot_required\":%s}",
                     reboot_required ? "true" : "false");
            request->send(200, "application/json", resp);
        });
    srv->addHandler(dmHandler);

    // MQTT config GET
    srv->on("/api/mqtt", HTTP_GET, [](AsyncWebServerRequest *request) {
        DynamicJsonDocument doc(512);
        JsonObject root = doc.to<JsonObject>();
        const MqttConfig& mq = settings.mqtt();
        root["enabled"] = mq.enabled;
        root["broker"] = mq.broker;
        root["port"] = mq.port;
        root["username"] = mq.username;
        root["password"] = mq.password;
        root["topic_prefix"] = mq.topic_prefix;
        root["publish_interval_ms"] = mq.publish_interval_ms;
        String out;
        serializeJson(doc, out);
        request->send(200, "application/json", out);
    });

    // MQTT config POST
    AsyncCallbackJsonWebHandler* mqHandler = new AsyncCallbackJsonWebHandler("/api/mqtt", [](AsyncWebServerRequest *request, JsonVariant& json) {
        if (!apiRequireAuth(request)) return;
        MqttConfig& mq = settings.mqtt();
        JsonObject obj = json.as<JsonObject>();
        mq.enabled = obj["enabled"] | mq.enabled;
        const char* b = obj["broker"]; if (b) strlcpy(mq.broker, b, sizeof(mq.broker));
        mq.port = obj["port"] | mq.port;
        const char* u = obj["username"]; if (u) strlcpy(mq.username, u, sizeof(mq.username));
        const char* p = obj["password"]; if (p) strlcpy(mq.password, p, sizeof(mq.password));
        const char* t = obj["topic_prefix"]; if (t) strlcpy(mq.topic_prefix, t, sizeof(mq.topic_prefix));
        mq.publish_interval_ms = obj["publish_interval_ms"] | mq.publish_interval_ms;
        settings.saveSettings();
        request->send(200, "application/json", F("{\"success\":true}"));
    });
    srv->addHandler(mqHandler);

    // Initialize sensors with configured I2C pins
    sensorManager.begin();

    // Initialize Dome controller (loads NVS, configures pins, determines boot state)
    domeController.begin();
    domeController.setStateChangeCallback(
        [](ShutterStatus s, const char* reason) {
            mqttClient.publishDomeState((int)s, reason);
        });

    // Initialize MQTT (no-op if disabled)
    mqttClient.begin();

    // Register ASCOM devices
    safetyMonitor.begin();
    alpacaServer.addDevice(&safetyMonitor);

    observingConditions.begin();
    alpacaServer.addDevice(&observingConditions);

    dome.begin();
    alpacaServer.addDevice(&dome);

    // Load Alpaca device settings (names, descriptions, thresholds)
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

    // Dome state machine (every iteration -- needs ms resolution for debouncing/timeouts)
    domeController.update((uint32_t)now);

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

        // Update ASCOM devices
        safetyMonitor.updateSafetyState(safe);
        observingConditions.update(sensorManager);

        // MQTT notifications on state change
        if (safe != previousSafe) {
            const char* reason = safe ? "All metrics safe" : "Safety threshold exceeded";
            mqttClient.publishSafetyState(safe, reason);
            previousSafe = safe;
        }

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
