#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <ArduinoJson.h>
#include "SensorBase.h"
#include "Config.h"

class BME280Sensor : public SensorBase {
public:
    BME280Sensor(TwoWire& wire, uint8_t address = DEFAULT_BME280_ADDR);

    // ISensor interface
    bool         begin() override;
    bool         read() override;
    const char*  name() const override { return "BME280"; }
    void         setAddress(uint8_t a) { _address = a; }
    uint32_t     provides() const override {
        using sensorcore::measurementBit; using sensorcore::Measurement;
        return measurementBit(Measurement::Temperature) | measurementBit(Measurement::Humidity) |
               measurementBit(Measurement::Pressure) | measurementBit(Measurement::DewPoint);
    }
    void         applyConfig(const HardwareConfig& hw) override { _address = hw.bme280_addr; }
    void         toJson(JsonObject& obj) const override;

private:
    Adafruit_BME280 _bme;
    TwoWire&        _wire;
    uint8_t         _address;
    bool            _initialized = false;

    // Latest readings (for toJson; the registry reads the SensorBase cache)
    float _temperature = NAN;
    float _humidity    = NAN;
    float _pressure    = NAN;
    float _dewpoint    = NAN;

    // Plausibility ranges -- readings outside are treated as a failed read
    static constexpr float T_MIN_C = -50.0f, T_MAX_C = 70.0f;
    static constexpr float RH_MIN = 0.0f,    RH_MAX = 100.0f;
    static constexpr float P_MIN_HPA = 300.0f, P_MAX_HPA = 1100.0f;

};
