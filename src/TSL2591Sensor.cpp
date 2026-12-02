#include "TSL2591Sensor.h"

using namespace sensorcore;

// Register map (TSL2591 datasheet). Command byte: 0xA0 = CMD | normal transaction.
static constexpr uint8_t REG_ENABLE  = 0x00;
static constexpr uint8_t REG_CONTROL = 0x01;
static constexpr uint8_t REG_ID      = 0x12;
static constexpr uint8_t REG_STATUS  = 0x13;
static constexpr uint8_t REG_C0DATAL = 0x14;   // C0L C0H C1L C1H, auto-increment
static constexpr uint8_t CMD_NORMAL  = 0xA0;
static constexpr uint8_t ENABLE_PON  = 0x01;
static constexpr uint8_t ENABLE_AEN  = 0x02;
static constexpr uint8_t STATUS_AVALID = 0x01;
static constexpr uint8_t DEVICE_ID   = 0x50;

// Gain / integration ladder, least to most sensitive. Gain multipliers as in the
// Adafruit TSL2591 library (LOW=1, MED=25, HIGH=428, MAX=9876).
struct Level { uint8_t gainBits; float gain; uint8_t atimeBits; uint16_t atimeMs; };
static const Level kLevels[] = {
    { 0x00, 1.0f,    0, 100 },
    { 0x10, 25.0f,   0, 100 },
    { 0x20, 428.0f,  0, 100 },
    { 0x30, 9876.0f, 0, 100 },
    { 0x30, 9876.0f, 2, 300 },
    { 0x30, 9876.0f, 5, 600 },
};
static constexpr uint8_t kLevelCount = sizeof(kLevels) / sizeof(kLevels[0]);

// Digital full scale: 36863 counts at 100 ms integration, 65535 otherwise. Treat >= 98 % as saturated.
static inline uint16_t satLimit(uint16_t atimeMs) { return atimeMs == 100 ? 36000 : 64224; }
static constexpr uint16_t kLowCounts = 100;   // C0 below this -> try more sensitivity

TSL2591Sensor::TSL2591Sensor(TwoWire& wire, const float* sqmOffset, uint8_t address)
    : _wire(wire), _address(address), _sqmOffset(sqmOffset) {}

bool TSL2591Sensor::writeReg(uint8_t reg, uint8_t val)
{
    _wire.beginTransmission(_address);
    _wire.write((uint8_t)(CMD_NORMAL | reg));
    _wire.write(val);
    return _wire.endTransmission() == 0;
}

bool TSL2591Sensor::readRegs(uint8_t reg, uint8_t* buf, uint8_t n)
{
    _wire.beginTransmission(_address);
    _wire.write((uint8_t)(CMD_NORMAL | reg));
    if (_wire.endTransmission(false) != 0) return false;
    if (_wire.requestFrom((int)_address, (int)n) != n) return false;
    for (uint8_t i = 0; i < n; i++) buf[i] = (uint8_t)_wire.read();
    return true;
}

bool TSL2591Sensor::applyLevel(uint8_t level)
{
    const Level& L = kLevels[level];
    if (!writeReg(REG_CONTROL, (uint8_t)(L.gainBits | L.atimeBits))) return false;
    _level = level;
    _cfgMs = (uint32_t)millis();
    return true;
}

bool TSL2591Sensor::begin()
{
    uint8_t id = 0;
    _initialized = readRegs(REG_ID, &id, 1) && id == DEVICE_ID;
    _state = State::Unconfigured;
    if (_initialized) {
        commitReconnected();
        Serial.println(F("# TSL2591: initialized OK"));
    } else {
        Serial.printf("# TSL2591: init FAILED at address 0x%02X\n", _address);
    }
    return _initialized;
}

bool TSL2591Sensor::read()
{
    _totalReads++;
    auto fail = [this]() { _failedReads++; _state = State::Unconfigured; commitFailure(); return false; };

    if (!_initialized) return fail();

    const uint32_t now = (uint32_t)millis();

    if (_state == State::Unconfigured) {
        // Power on + enable ALS, set gain/integration, return immediately.
        if (!writeReg(REG_ENABLE, ENABLE_PON | ENABLE_AEN)) return fail();
        if (!applyLevel(_level)) return fail();
        _state = State::Integrating;
        return false;
    }

    // Integrating: wait (without blocking) for two full integration cycles since the last
    // gain/integration write so the sample cannot mix settings, and for STATUS.AVALID.
    const Level& L = kLevels[_level];
    if ((uint32_t)(now - _cfgMs) < (uint32_t)(2u * L.atimeMs + 10u)) return false;

    uint8_t st = 0;
    if (!readRegs(REG_STATUS, &st, 1)) return fail();
    if (!(st & STATUS_AVALID)) return false;

    uint8_t d[4];
    if (!readRegs(REG_C0DATAL, d, 4)) return fail();   // one 4-byte burst = coherent C0/C1
    const uint16_t c0 = (uint16_t)(d[0] | (d[1] << 8));
    const uint16_t c1 = (uint16_t)(d[2] | (d[3] << 8));

    // Auto-gain: at most one step per poll; the sample taken at the old setting is discarded.
    const uint16_t sat = satLimit(L.atimeMs);
    if (c0 >= sat || c1 >= sat) {
        _lux = NAN; _sqm = NAN;
        if (_level > 0) {
            if (!applyLevel(_level - 1)) return fail();
        }
        commitNoValue();                 // saturated: no value (never serve a stale lux)
        return false;
    }
    if (c0 < kLowCounts && _level + 1 < kLevelCount) {
        if (!applyLevel(_level + 1)) return fail();
        return false;                    // keep the previous value, discard this sample
    }

    // Lux per the Adafruit TSL2591 library (calculateLux, DF=408, coefficients B=1.64,
    // C=0.59, D=0.86): cpl = atime_ms * gain / 408; lux = max((C0-B*C1)/cpl, (C*C0-D*C1)/cpl)
    const float cpl  = (L.atimeMs * L.gain) / 408.0f;
    const float lux1 = ((float)c0 - 1.64f * (float)c1) / cpl;
    const float lux2 = (0.59f * (float)c0 - 0.86f * (float)c1) / cpl;
    float lux = lux1 > lux2 ? lux1 : lux2;
    if (lux < 0.0f) lux = 0.0f;

    _lux = lux;
    // UNCALIBRATED ESTIMATE: sqmFromLux assumes a photopic lux reading and the standard
    // 108000 lux = 0 mag/arcsec^2 reference; the TSL2591 is not calibrated against an SQM.
    _sqm = sqmFromLux(lux, _sqmOffset ? *_sqmOffset : 0.0f);
    stage(Measurement::SkyBrightness, _lux);
    stage(Measurement::SkyQuality,    _sqm);
    commitSuccess();
    return true;
}

void TSL2591Sensor::toJson(JsonObject& obj) const
{
    obj["sky_brightness"] = serialized(isnan(_lux) ? "null" : String(_lux, 5));
    obj["sky_quality"]    = serialized(isnan(_sqm) ? "null" : String(_sqm, 2));
    obj["health"]       = healthToString(health());
    obj["total_reads"]  = _totalReads;
    obj["failed_reads"] = _failedReads;
}
