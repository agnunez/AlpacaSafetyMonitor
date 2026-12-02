#pragma once

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFiClient.h>
#include "SettingsManager.h"
#include "Config.h"
#include "RoofTypes.h"

class MqttClient {
public:
    explicit MqttClient(SettingsManager& settings);

    void begin();
    void loop();

    // <prefix>/state (retained): effective safety as reported by Alpaca IsSafe
    void publishSafetyState(bool isSafe, const char* verdict, const char* reason);
    void publishSensorValues(const char* json);
    void publishDomeState(int state, const char* reason);

    bool isConnected();

    // Tunables (candidates to become configurable)
    static constexpr unsigned long RECONNECT_MIN_MS   = 5000;
    static constexpr unsigned long RECONNECT_MAX_MS   = 60000;
    static constexpr uint16_t      BUFFER_SIZE        = 1024;
    static constexpr uint16_t      SOCKET_TIMEOUT_S   = 2;   // PubSubClient read timeout and TCP connect timeout

private:
    SettingsManager& _settings;
    WiFiClient _wifiClient;
    PubSubClient _mqttClient;

    unsigned long _nextAttemptMs;
    unsigned long _backoffMs;
    bool _initialized;

    bool _reconnect();
    bool _ready();
    void _topic(char* out, size_t n, const char* suffix) const;
    bool _publish(const char* topic, const char* payload, size_t len, bool retained);
};
