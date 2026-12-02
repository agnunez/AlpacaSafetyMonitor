#include "MqttClient.h"
#include <WiFi.h>
#include <ArduinoJson.h>

MqttClient::MqttClient(SettingsManager& settings)
    : _settings(settings)
    , _mqttClient(_wifiClient)
    , _nextAttemptMs(0)
    , _backoffMs(RECONNECT_MIN_MS)
    , _initialized(false)
{
}

void MqttClient::begin()
{
    const MqttConfig& cfg = _settings.mqtt();

    if (!cfg.enabled) {
        Serial.println(F("# MqttClient: MQTT disabled, skipping init"));
        return;
    }

    if (strlen(cfg.broker) == 0) {
        Serial.println(F("# MqttClient: No broker configured, skipping init"));
        return;
    }

    _mqttClient.setServer(cfg.broker, cfg.port);
    _mqttClient.setBufferSize(BUFFER_SIZE);
    _mqttClient.setSocketTimeout(SOCKET_TIMEOUT_S);
    _wifiClient.setTimeout(SOCKET_TIMEOUT_S);   // TCP connect timeout (WiFiClient, seconds)
    _nextAttemptMs = millis() + RECONNECT_MIN_MS;
    _initialized = true;

    Serial.printf("# MqttClient: Configured for %s:%d, topic prefix '%s'\n",
                  cfg.broker, cfg.port, cfg.topic_prefix);
}

void MqttClient::loop()
{
    if (!_initialized || !_settings.mqtt().enabled) {
        return;
    }

    if (!_mqttClient.connected()) {
        // Never attempt a TCP connect without WiFi: it would only burn the timeout
        if (WiFi.status() != WL_CONNECTED) return;
        unsigned long now = millis();
        if ((long)(now - _nextAttemptMs) >= 0) {
            if (_reconnect()) {
                _backoffMs = RECONNECT_MIN_MS;
            } else {
                _nextAttemptMs = millis() + _backoffMs;
                _backoffMs = (_backoffMs * 2 > RECONNECT_MAX_MS) ? RECONNECT_MAX_MS : _backoffMs * 2;
            }
        }
    } else {
        _mqttClient.loop();
    }
}

bool MqttClient::_ready()
{
    return _initialized && _settings.mqtt().enabled && _mqttClient.connected();
}

void MqttClient::_topic(char* out, size_t n, const char* suffix) const
{
    snprintf(out, n, "%s/%s", _settings.mqtt().topic_prefix, suffix);
}

bool MqttClient::_publish(const char* topic, const char* payload, size_t len, bool retained)
{
    bool ok = _mqttClient.publish(topic, (const uint8_t*)payload, (unsigned int)len, retained);
    if (!ok) {
        Serial.printf("# MqttClient: publish to '%s' FAILED (len=%u, buffer=%u)\n",
                      topic, (unsigned)len, (unsigned)BUFFER_SIZE);
    }
    return ok;
}

void MqttClient::publishSafetyState(bool isSafe, const char* reason)
{
    if (!_ready()) return;

    char topic[128];
    _topic(topic, sizeof(topic), "state");

    StaticJsonDocument<256> doc;
    doc["isSafe"] = isSafe;
    doc["reason"] = reason ? reason : "";   // ArduinoJson escapes the string

    char payload[256];
    size_t len = serializeJson(doc, payload, sizeof(payload));
    _publish(topic, payload, len, true);    // retained: late subscribers get the last state
}

void MqttClient::publishSensorValues(const char* json)
{
    if (!_ready() || !json) return;

    char topic[128];
    _topic(topic, sizeof(topic), "sensors");
    _publish(topic, json, strlen(json), false);
}

void MqttClient::publishSensorFailure(const char* sensorName, bool failed)
{
    if (!_ready()) return;

    char suffix[96];
    snprintf(suffix, sizeof(suffix), "sensors/%s/health", sensorName ? sensorName : "unknown");
    char topic[192];
    _topic(topic, sizeof(topic), suffix);

    StaticJsonDocument<64> doc;
    doc["failed"] = failed;
    char payload[64];
    size_t len = serializeJson(doc, payload, sizeof(payload));
    _publish(topic, payload, len, true);
}

const char* MqttClient::domeStateName(int state)
{
    switch (state) {
        case 0: return "Open";
        case 1: return "Closed";
        case 2: return "Opening";
        case 3: return "Closing";
        case 4: return "Error";
        default: return "Unknown";
    }
}

void MqttClient::publishDomeState(int state, const char* reason)
{
    if (!_ready()) return;

    char topic[128];
    _topic(topic, sizeof(topic), "dome/state");

    StaticJsonDocument<256> doc;
    doc["state"]  = state;
    doc["name"]   = domeStateName(state);
    doc["reason"] = reason ? reason : "";

    char payload[256];
    size_t len = serializeJson(doc, payload, sizeof(payload));
    _publish(topic, payload, len, true);
}

bool MqttClient::isConnected()
{
    if (!_initialized || !_settings.mqtt().enabled) {
        return false;
    }
    return _mqttClient.connected();
}

bool MqttClient::_reconnect()
{
    const MqttConfig& cfg = _settings.mqtt();

    Serial.printf("# MqttClient: Connecting to %s:%d...\n", cfg.broker, cfg.port);

    // Unique client ID from the hostname
    char clientId[48];
    snprintf(clientId, sizeof(clientId), "%s_%04X",
             _settings.hardware().hostname,
             (uint16_t)(ESP.getEfuseMac() & 0xFFFF));

    // Last Will: "offline" (retained) on <prefix>/status; "online" is published on connect
    char statusTopic[128];
    _topic(statusTopic, sizeof(statusTopic), "status");

    bool hasUser = strlen(cfg.username) > 0;
    bool connected = _mqttClient.connect(clientId,
                                         hasUser ? cfg.username : nullptr,
                                         hasUser ? cfg.password : nullptr,
                                         statusTopic, 0, true, "offline");

    if (connected) {
        Serial.println(F("# MqttClient: Connected"));
        _publish(statusTopic, "online", 6, true);
    } else {
        Serial.printf("# MqttClient: Connection failed, rc=%d\n", _mqttClient.state());
    }

    return connected;
}
