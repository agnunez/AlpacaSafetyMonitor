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

// Create instances once; afterwards only update addresses and re-begin them.
bool SensorManager::_beginSensors()
{
    const HardwareConfig& hw = _settings.hardware();

    if (!_bme) _bme = new BME280Sensor(*_wire, hw.bme280_addr);
    else       _bme->setAddress(hw.bme280_addr);
    if (!_mlx) _mlx = new MLX90614Sensor(*_wire, hw.mlx90614_addr);
    else       _mlx->setAddress(hw.mlx90614_addr);

    bool bmeOk = _bme->begin();
    bool mlxOk = _mlx->begin();

    if (bmeOk && mlxOk) {
        Serial.println(F("# SensorManager: all sensors initialized OK"));
    } else {
        Serial.println(F("# SensorManager: one or more sensors FAILED to initialize"));
    }
    return bmeOk && mlxOk;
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
    bool anyFailed = (_bme && _bme->health() == SensorHealth::FAILED) ||
                     (_mlx && _mlx->health() == SensorHealth::FAILED);
    if (anyFailed) {
        unsigned long now = millis();
        if (now - _lastBusRecoveryMs >= BUS_RECOVERY_INTERVAL_MS) {
            _lastBusRecoveryMs = now;
            _initWire();   // end bus, recover if SDA stuck, restart with timeout
        }
    }

    if (_bme) {
        if (_bme->health() == SensorHealth::FAILED) {
            _bme->tryReconnect();
        }
        _bme->read();
    }

    if (_mlx) {
        if (_mlx->health() == SensorHealth::FAILED) {
            _mlx->tryReconnect();
        }
        _mlx->read();
    }
}

// ---------------------------------------------------------------------------
// Aggregated accessors -- delegate to individual sensors
// ---------------------------------------------------------------------------
float SensorManager::temperature() const
{
    return _bme ? _bme->temperature() : NAN;
}

float SensorManager::humidity() const
{
    return _bme ? _bme->humidity() : NAN;
}

float SensorManager::pressure() const
{
    return _bme ? _bme->pressure() : NAN;
}

float SensorManager::dewpoint() const
{
    return _bme ? _bme->dewpoint() : NAN;
}

float SensorManager::skyTemperature() const
{
    return _mlx ? _mlx->skyTemperature() : NAN;
}

float SensorManager::ambientTemperature() const
{
    return _mlx ? _mlx->ambientTemp() : NAN;
}

float SensorManager::cloudCover() const
{
    return _mlx ? _mlx->cloudCover() : NAN;
}

float SensorManager::turbulenceDb() const
{
    return _mlx ? _mlx->noiseDb() : NAN;
}

// ---------------------------------------------------------------------------
// Health
// ---------------------------------------------------------------------------
bool SensorManager::allSensorsOk() const
{
    if (!_bme || !_mlx) return false;
    return _bme->health() == SensorHealth::OK
        && _mlx->health() == SensorHealth::OK;
}

SensorHealth SensorManager::overallHealth() const
{
    if (!_bme || !_mlx) return SensorHealth::FAILED;

    SensorHealth bh = _bme->health();
    SensorHealth mh = _mlx->health();

    // Worst-of: if either is FAILED, overall is FAILED; etc.
    if (bh == SensorHealth::FAILED || mh == SensorHealth::FAILED)
        return SensorHealth::FAILED;
    if (bh == SensorHealth::DEGRADED || mh == SensorHealth::DEGRADED)
        return SensorHealth::DEGRADED;
    return SensorHealth::OK;
}

// ---------------------------------------------------------------------------
// JSON health report for web UI
// ---------------------------------------------------------------------------
String SensorManager::healthJson() const
{
    DynamicJsonDocument doc(512);
    JsonObject root = doc.to<JsonObject>();

    root["overall"] = healthToString(overallHealth());

    if (_bme) {
        JsonObject bmeObj = root.createNestedObject("bme280");
        _bme->toJson(bmeObj);
    }

    if (_mlx) {
        JsonObject mlxObj = root.createNestedObject("mlx90614");
        _mlx->toJson(mlxObj);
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
