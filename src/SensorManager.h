#pragma once
#include <Arduino.h>
#include <Wire.h>
#include <atomic>
#include <ArduinoJson.h>
#include "ISensor.h"
#include "SensorBase.h"
#include "SensorCore.h"
#include "BME280Sensor.h"
#include "MLX90614Sensor.h"
#include "TSL2591Sensor.h"
#include "SettingsManager.h"

// Sensor registry. Sensors are created once at boot (registration order == provider
// priority). update() polls them (I2C, loop() context only). read()/provides()/... are
// cached-only and safe to call from the AsyncTCP task.
class SensorManager {
public:
    explicit SensorManager(SettingsManager& settings);

    // Initialize Wire bus and all sensors
    bool begin();

    // Poll all sensors; attempt reconnect on failed ones
    void update();

    // --- Registry accessors (cached values only; never touch I2C; thread-safe) ---
    // First healthy (not FAILED) registered sensor providing m that has a finite value.
    // Registration order is the priority. ageMs = time since that sensor's last success.
    bool read(sensorcore::Measurement m, float& v, uint32_t& ageMs, const char*& sensorName) const;

    // Convenience: value or NaN
    float valueOrNan(sensorcore::Measurement m) const;

    // True when a sensor that provides m has initialised successfully at least once
    // (sticky: a sensor that fails later still counts, its reads then report no value).
    // A sensor absent since boot does not count, so Alpaca reports its measurements as
    // not implemented instead of "no value" forever. Safe to call from any task.
    bool provides(sensorcore::Measurement m) const {
        return (_availableMask.load(std::memory_order_relaxed) & sensorcore::measurementBit(m)) != 0;
    }

    // "<name> sensor, health <h>" for the first registered provider of m. False if none.
    bool sensorDescription(sensorcore::Measurement m, char* out, size_t n) const;

    // Smallest age over sensors that ever delivered data. False if none.
    bool minAgeMs(uint32_t& out) const;

    size_t            sensorCount() const { return _count; }
    const SensorBase* sensorAt(size_t i) const { return i < _count ? _sensors[i] : nullptr; }

    // --- Health ---
    SensorHealth overallHealth() const;

    // JSON health report for web UI / MQTT / diagnostics
    String healthJson() const;

    // Re-initialize the Wire bus and all sensors from the current settings
    // (I2C pins and sensor addresses). Sensor instances are reused (never
    // deleted). Call from loop() context only (not from an async web handler).
    void reconfigureI2C();

private:
    SettingsManager& _settings;

    TwoWire*        _wire = nullptr;

    // Registry: created once at boot (_beginSensors), never modified afterwards.
    static constexpr size_t kMaxSensors = 8;
    SensorBase*     _sensors[kMaxSensors] = {};
    size_t          _count = 0;
    std::atomic<uint32_t> _availableMask{0};   // written in loop(), read by the async task
    void _markStarted(size_t i) { _availableMask.fetch_or(_sensors[i]->provides(), std::memory_order_relaxed); }

    unsigned long   _lastBusRecoveryMs = 0;

    // Bus/transaction timeout so a stuck slave cannot block loop() for long
    static constexpr uint16_t I2C_TIMEOUT_MS = 50;
    static constexpr unsigned long BUS_RECOVERY_INTERVAL_MS = 10000;

    void _initWire();
    // If SDA is held low by a slave, clock SCL up to 9 times + STOP. Wire must be ended.
    static void _recoverBusIfStuck(int sda, int scl);
    bool _beginSensors();
};
