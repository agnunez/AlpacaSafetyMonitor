#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_MLX90614.h>
#include <ArduinoJson.h>
#include "ISensor.h"
#include "CircularBuffer.h"
#include "Config.h"

class MLX90614Sensor : public ISensor {
public:
    explicit MLX90614Sensor(TwoWire& wire, uint8_t address = DEFAULT_MLX90614_ADDR);

    // ISensor interface
    bool         begin() override;
    bool         read() override;
    const char*  name() const override { return "MLX90614"; }
    SensorHealth health() const override;
    uint16_t     consecutiveFailures() const override { return _consecutiveFailures; }
    bool         tryReconnect() override;
    void         setAddress(uint8_t a) { _address = a; }
    uint32_t     lastSuccessMs() const override { return _lastSuccessMs; }
    bool         hasValidData() const override { return _hasData; }
    void         toJson(JsonObject& obj) const override;

    // Typed accessors
    float ambientTemp()    const { return _ambientTemp; }
    float objectTemp()     const { return _objectTemp; }
    float skyTemperature() const { return _skyTemperature; }
    float cloudCover()     const { return _cloudCover; }
    float noiseDb()        const { return _noiseDb; }

private:
    Adafruit_MLX90614 _mlx;
    TwoWire&          _wire;
    uint8_t           _address;
    bool              _initialized = false;
    bool              _hasData = false;
    uint32_t          _lastSuccessMs = 0;

    // Latest readings
    float _ambientTemp    = NAN;
    float _objectTemp     = NAN;
    float _skyTemperature = NAN;
    float _cloudCover     = NAN;
    float _noiseDb        = 0.0f;

    // Circular buffer for sky temperature noise/turbulence calculation
    CircularBuffer<float, 24> _skyBuffer;
    float  _cbNoise[24] = {};    // per-instance noise samples (ring)
    size_t _noiseIdx   = 0;
    size_t _noiseCount = 0;      // number of filled slots

    // Health tracking
    uint16_t      _consecutiveFailures = 0;
    unsigned long _totalReads           = 0;
    unsigned long _failedReads          = 0;
    unsigned long _lastReconnectAttempt = 0;

    // Plausibility range for MLX90614 temperatures (sensor spec: -70..380 object, -40..125 ambient)
    static constexpr float TA_MIN_C = -40.0f, TA_MAX_C = 125.0f;
    static constexpr float TO_MIN_C = -70.0f, TO_MAX_C = 380.0f;

    static constexpr uint16_t DEGRADED_THRESHOLD     = 1;
    static constexpr uint16_t FAILED_THRESHOLD       = 5;
    static constexpr unsigned long RECONNECT_INTERVAL_MS = 10000;

    // Proprietary sky temperature correction (from original meteo.cpp)
    static float tsky_calc(float ts, float ta);

    // Noise dB calculation from circular buffer
    float noiseDbCalc() const;

    // Add a sky temperature sample and update noise tracking
    void addSkyReading(float skyTemp);
};
