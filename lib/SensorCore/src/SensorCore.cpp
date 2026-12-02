#include "SensorCore.h"
#include <cmath>

namespace sensorcore {

static char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

bool measurementFromProperty(const char* name, Measurement& out)
{
    if (!name) return false;
    for (size_t i = 0; i < kMeasurementCount; i++) {
        const char* a = name;
        const char* b = kMeasurementTable[i].property;
        while (*a && *b && lower(*a) == *b) { a++; b++; }
        if (!*a && !*b) { out = kMeasurementTable[i].m; return true; }
    }
    return false;
}

int selectProvider(const ProviderInfo* list, size_t n, Measurement m, uint32_t maxAgeMs)
{
    const uint32_t bit = measurementBit(m);
    for (size_t i = 0; i < n; i++) {
        if ((list[i].provides & bit) && list[i].healthy && list[i].hasValue && list[i].ageMs <= maxAgeMs)
            return (int)i;
    }
    return -1;
}

float sqmFromLux(float lux, float offset, bool saturated)
{
    if (saturated || !(lux > 0.0f) || !std::isfinite(lux)) return NAN;
    return (float)(log10((double)lux / 108000.0) / -0.4) + offset;
}

} // namespace sensorcore
