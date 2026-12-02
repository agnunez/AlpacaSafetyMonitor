#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <ArduinoJson.h>
#include "SensorBase.h"
#include "Config.h"

// TSL2591 ambient light sensor (I2C 0x29): sky brightness (lux) + SQM estimate.
// Direct register access over Wire; NEVER blocks: read() is a small state machine that
// configures the sensor on one poll and fetches the finished sample on a later poll
// (no waiting for integration, no Adafruit blocking read).
class TSL2591Sensor : public SensorBase {
public:
    // sqmOffset: live view of the calibration offset setting (read each sample; may be null = 0)
    explicit TSL2591Sensor(TwoWire& wire, const float* sqmOffset = nullptr, uint8_t address = DEFAULT_TSL2591_ADDR);

    bool        begin() override;
    // true  = a fresh valid sample was published by this call.
    // false = nothing new (configuring / integrating / gain step / saturated) or I2C failure
    //         (only the latter counts as a failed read).
    bool        read() override;
    const char* name() const override { return "TSL2591"; }
    uint32_t    provides() const override {
        using sensorcore::measurementBit; using sensorcore::Measurement;
        return measurementBit(Measurement::SkyBrightness) | measurementBit(Measurement::SkyQuality);
    }
    void        toJson(JsonObject& obj) const override;

private:
    TwoWire& _wire;
    uint8_t  _address;
    const float* _sqmOffset;
    bool     _initialized = false;

    enum class State : uint8_t { Unconfigured, Integrating };
    State    _state = State::Unconfigured;
    uint8_t  _level = 3;            // index into the gain/integration ladder
    uint32_t _cfgMs = 0;            // when the current gain/integration was written

    float _lux = NAN;               // for toJson
    float _sqm = NAN;

    bool writeReg(uint8_t reg, uint8_t val);
    bool readRegs(uint8_t reg, uint8_t* buf, uint8_t n);
    bool applyLevel(uint8_t level);
};
