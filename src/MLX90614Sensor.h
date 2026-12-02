#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_MLX90614.h>
#include <ArduinoJson.h>
#include "SensorBase.h"
#include "CircularBuffer.h"
#include "Config.h"

class MLX90614Sensor : public SensorBase {
public:
    explicit MLX90614Sensor(TwoWire& wire, uint8_t address = DEFAULT_MLX90614_ADDR);

    // ISensor interface
    bool         begin() override;
    bool         read() override;
    const char*  name() const override { return "MLX90614"; }
    void         setAddress(uint8_t a) { _address = a; }
    uint32_t     provides() const override {
        using sensorcore::measurementBit; using sensorcore::Measurement;
        return measurementBit(Measurement::SkyTemperature) | measurementBit(Measurement::CloudCover);
    }
    void         applyConfig(const HardwareConfig& hw) override { _address = hw.mlx90614_addr; }
    void         toJson(JsonObject& obj) const override;

private:
    Adafruit_MLX90614 _mlx;
    TwoWire&          _wire;
    uint8_t           _address;
    bool              _initialized = false;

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

    // Plausibility range for MLX90614 temperatures (sensor spec: -70..380 object, -40..125 ambient)
    static constexpr float TA_MIN_C = -40.0f, TA_MAX_C = 125.0f;
    static constexpr float TO_MIN_C = -70.0f, TO_MAX_C = 380.0f;


    // Proprietary sky temperature correction (from original meteo.cpp)
    static float tsky_calc(float ts, float ta);

    // Noise dB calculation from circular buffer
    float noiseDbCalc() const;

    // Add a sky temperature sample and update noise tracking
    void addSkyReading(float skyTemp);
};
