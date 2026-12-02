#include "SensorManager.h"

SensorManager::SensorManager(SettingsManager& settings)
    : _settings(settings)
{
}

// ---------------------------------------------------------------------------
// I2C bus recovery: a slave that lost a clock edge may hold SDA low forever.
// Toggle SCL up to 9 times until SDA is released, then issue a STOP.
// ---------------------------------------------------------------------------
void SensorManager::_recoverBusIfStuck(int sda, int scl)
{
    pinMode(sda, INPUT_PULLUP);
    pinMode(scl, INPUT_PULLUP);
    delayMicroseconds(10);
    if (digitalRead(sda) == HIGH) return;

    Serial.println(F("# SensorManager: SDA stuck low, running I2C bus recovery"));
    pinMode(scl, OUTPUT_OPEN_DRAIN);
    digitalWrite(scl, HIGH);
    for (int i = 0; i < 9 && digitalRead(sda) == LOW; i++) {
        digitalWrite(scl, LOW);  delayMicroseconds(5);
        digitalWrite(scl, HIGH); delayMicroseconds(5);
    }
    // STOP condition: SDA low -> high while SCL high
    pinMode(sda, OUTPUT_OPEN_DRAIN);
    digitalWrite(sda, LOW);  delayMicroseconds(5);
    digitalWrite(scl, HIGH); delayMicroseconds(5);
    digitalWrite(sda, HIGH); delayMicroseconds(5);
    pinMode(sda, INPUT_PULLUP);
    pinMode(scl, INPUT_PULLUP);
    Serial.printf("# SensorManager: bus recovery %s\n",
                  digitalRead(sda) == HIGH ? "OK" : "FAILED (SDA still low)");
}

// ---------------------------------------------------------------------------
// Wire bus initialization using configurable SDA/SCL from SettingsManager
// ---------------------------------------------------------------------------
void SensorManager::_initWire()
{
    const HardwareConfig& hw = _settings.hardware();

    Wire.end();
    _recoverBusIfStuck(hw.i2c_sda, hw.i2c_scl);
    Wire.setPins(hw.i2c_sda, hw.i2c_scl);
    Wire.begin();
    Wire.setTimeOut(I2C_TIMEOUT_MS);
    _wire = &Wire;

    Serial.printf("# SensorManager: Wire started on SDA=%d SCL=%d (timeout %u ms)\n",
                  hw.i2c_sda, hw.i2c_scl, (unsigned)I2C_TIMEOUT_MS);
}

// Create instances once (registration order == provider priority); afterwards only
// re-apply addresses and re-begin them.
bool SensorManager::_beginSensors()
{
    const HardwareConfig& hw = _settings.hardware();

    if (_count == 0) {
        _sensors[_count++] = new BME280Sensor(*_wire, hw.bme280_addr);
        _sensors[_count++] = new MLX90614Sensor(*_wire, hw.mlx90614_addr);
        if (hw.tsl2591_enabled) _sensors[_count++] = new TSL2591Sensor(*_wire, &hw.sqm_offset);
        for (size_t i = 0; i < _count; i++) _providesMask |= _sensors[i]->provides();
    } else {
        for (size_t i = 0; i < _count; i++) _sensors[i]->applyConfig(hw);
    }

    bool allOk = true;
    for (size_t i = 0; i < _count; i++) allOk = _sensors[i]->begin() && allOk;

    Serial.println(allOk ? F("# SensorManager: all sensors initialized OK")
                         : F("# SensorManager: one or more sensors FAILED to initialize"));
    return allOk;
}

// ---------------------------------------------------------------------------
// begin() -- call once from setup()
// ---------------------------------------------------------------------------
bool SensorManager::begin()
{
    _initWire();
    return _beginSensors();
}

// ---------------------------------------------------------------------------
// update() -- call periodically from loop()
// ---------------------------------------------------------------------------
void SensorManager::update()
{
    bool anyFailed = false;
    for (size_t i = 0; i < _count; i++)
        if (_sensors[i]->health() == SensorHealth::FAILED) anyFailed = true;
    if (anyFailed) {
        unsigned long now = millis();
        if (now - _lastBusRecoveryMs >= BUS_RECOVERY_INTERVAL_MS) {
            _lastBusRecoveryMs = now;
            _initWire();   // end bus, recover if SDA stuck, restart with timeout
        }
    }

    for (size_t i = 0; i < _count; i++) {
        if (_sensors[i]->health() == SensorHealth::FAILED) _sensors[i]->tryReconnect();
        _sensors[i]->read();   // I2C happens here only (loop context); TSL2591 never blocks
    }
}

// ---------------------------------------------------------------------------
// Registry reads -- cached values only (no I2C, short spinlock copy per sensor)
// ---------------------------------------------------------------------------
bool SensorManager::read(sensorcore::Measurement m, float& v, uint32_t& ageMs, const char*& sensorName) const
{
    using namespace sensorcore;
    ProviderInfo info[kMaxSensors];
    float        vals[kMaxSensors];
    const uint32_t now = (uint32_t)millis();
    for (size_t i = 0; i < _count; i++) {
        uint32_t lastOk = 0; SensorHealth h = SensorHealth::FAILED; bool hasData = false;
        vals[i] = NAN;
        info[i].provides = _sensors[i]->provides();
        info[i].hasValue = _sensors[i]->snapshot(m, vals[i], lastOk, h, hasData) && hasData;
        info[i].healthy  = (h != SensorHealth::FAILED);
        info[i].ageMs    = now - lastOk;
    }
    // Registration order IS the priority.
    int idx = selectProvider(info, _count, m);
    if (idx < 0) return false;
    v = vals[idx];
    ageMs = info[idx].ageMs;
    sensorName = _sensors[idx]->name();
    return true;
}

float SensorManager::valueOrNan(sensorcore::Measurement m) const
{
    float v; uint32_t age; const char* nm;
    return read(m, v, age, nm) ? v : NAN;
}

bool SensorManager::sensorDescription(sensorcore::Measurement m, char* out, size_t n) const
{
    for (size_t i = 0; i < _count; i++) {
        if (_sensors[i]->provides() & sensorcore::measurementBit(m)) {
            snprintf(out, n, "%s sensor, health %s", _sensors[i]->name(), healthToString(_sensors[i]->health()));
            return true;
        }
    }
    return false;
}

bool SensorManager::minAgeMs(uint32_t& out) const
{
    bool any = false;
    const uint32_t now = (uint32_t)millis();
    for (size_t i = 0; i < _count; i++) {
        if (!_sensors[i]->hasValidData()) continue;
        uint32_t age = now - _sensors[i]->lastSuccessMs();
        if (!any || age < out) { out = age; any = true; }
    }
    return any;
}

// ---------------------------------------------------------------------------
// Health
// ---------------------------------------------------------------------------
bool SensorManager::allSensorsOk() const
{
    if (_count == 0) return false;
    for (size_t i = 0; i < _count; i++)
        if (_sensors[i]->health() != SensorHealth::OK) return false;
    return true;
}

SensorHealth SensorManager::overallHealth() const
{
    if (_count == 0) return SensorHealth::FAILED;
    // Worst-of: any FAILED -> FAILED; else any DEGRADED -> DEGRADED
    SensorHealth worst = SensorHealth::OK;
    for (size_t i = 0; i < _count; i++) {
        SensorHealth h = _sensors[i]->health();
        if ((uint8_t)h > (uint8_t)worst) worst = h;
    }
    return worst;
}

// ---------------------------------------------------------------------------
// JSON health report (web UI, MQTT)
// ---------------------------------------------------------------------------
String SensorManager::healthJson() const
{
    using namespace sensorcore;
    DynamicJsonDocument doc(4096);
    JsonObject root = doc.to<JsonObject>();

    root["overall"] = healthToString(overallHealth());

    // Legacy per-sensor objects, keyed by lowercase sensor name ("bme280", "mlx90614", ...)
    for (size_t i = 0; i < _count; i++) {
        String key = _sensors[i]->name();
        key.toLowerCase();
        JsonObject o = root.createNestedObject(key);
        _sensors[i]->toJson(o);
    }

    // Generic array
    const uint32_t now = (uint32_t)millis();
    JsonArray arr = root.createNestedArray("sensors");
    for (size_t i = 0; i < _count; i++) {
        JsonObject o = arr.createNestedObject();
        o["name"]   = _sensors[i]->name();
        o["health"] = healthToString(_sensors[i]->health());
        if (_sensors[i]->hasValidData()) o["age_ms"] = (uint32_t)(now - _sensors[i]->lastSuccessMs());
        else                             o["age_ms"] = nullptr;
        JsonObject vals = o.createNestedObject("values");
        for (size_t k = 0; k < kMeasurementCount; k++) {
            Measurement m = (Measurement)k;
            if (!(_sensors[i]->provides() & measurementBit(m))) continue;
            float v;
            if (_sensors[i]->value(m, v))
                vals[kMeasurementTable[k].jsonKey] = serialized(String(v, m == Measurement::SkyBrightness ? 4 : 2));
            else
                vals[kMeasurementTable[k].jsonKey] = nullptr;
        }
    }

    String output;
    serializeJson(doc, output);
    return output;
}

// ---------------------------------------------------------------------------
// reconfigureI2C() -- re-init bus + sensors from current settings (reuses instances)
// ---------------------------------------------------------------------------
void SensorManager::reconfigureI2C()
{
    Serial.println(F("# SensorManager: reconfiguring I2C bus..."));
    _initWire();
    _beginSensors();
}
