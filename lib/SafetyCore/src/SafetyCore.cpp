#include "SafetyCore.h"
#include <cmath>

namespace safetycore {

float dewPoint(float tempC, float rhPercent)
{
    if (std::isnan(tempC) || std::isnan(rhPercent)) return NAN;
    if (tempC < kMagnusMinC || tempC > kMagnusMaxC) return NAN;
    if (rhPercent <= 0.0f) return NAN;
    if (rhPercent > 100.0f) rhPercent = 100.0f;
    double t = tempC;
    double gamma = std::log(rhPercent / 100.0) + (kMagnusA * t) / (kMagnusB + t);
    return (float)((kMagnusB * gamma) / (kMagnusA - gamma));
}

float clampWeight(float w)
{
    if (std::isnan(w) || w <= 0.0f) return 0.0f;
    if (w > 1.0f) return 1.0f;
    return w;
}

AggregateResult aggregate(const MetricInput* m, size_t n)
{
    AggregateResult r;
    r.safe = false; r.score = 0.0f; r.activeCount = 0; r.validCount = 0; r.vetoTripped = false;

    float sum = 0.0f, total = 0.0f;
    bool vetoPresent = false;

    for (size_t i = 0; i < n; i++) {
        if (!m[i].enabled) continue;
        r.activeCount++;
        if (m[i].valid) r.validCount++;

        if (m[i].veto) {
            vetoPresent = true;
            if (!m[i].valid || !m[i].safe) r.vetoTripped = true;
        } else if (m[i].valid) {
            float w = clampWeight(m[i].weight);
            total += w;
            if (m[i].safe) sum += w;
        }
    }

    if (r.activeCount == 0 || r.validCount == 0 || r.vetoTripped) {
        return r;   // Unsafe
    }

    if (total > 0.0f) {
        r.score = sum / total;
        r.safe  = r.score > 0.5f;
    } else if (vetoPresent) {
        r.score = 1.0f;   // only vetoes decide, and all are valid + safe
        r.safe  = true;
    }
    return r;
}

Thresholds normalizeThresholds(float arm, float disarm, Direction dir)
{
    Thresholds t = { arm, disarm, false };
    if (std::isnan(arm) || std::isnan(disarm)) return t;
    bool reversed = (dir == Direction::SafeAbove) ? (arm < disarm) : (arm > disarm);
    if (reversed) {
        t.arm = disarm;
        t.disarm = arm;
        t.swapped = true;
    }
    return t;
}

bool hysteresisStep(bool wasSafe, float value, float arm, float disarm,
                    Direction dir, bool* swapped)
{
    Thresholds t = normalizeThresholds(arm, disarm, dir);
    if (swapped) *swapped = t.swapped;
    if (std::isnan(value)) return false;

    if (dir == Direction::SafeAbove) {
        if (wasSafe) return !(value < t.disarm);
        return value > t.arm;
    }
    if (wasSafe) return !(value > t.disarm);
    return value < t.arm;
}

float trendRatePerMin(const float* values, const uint32_t* timesMs, size_t n,
                      size_t minSamples)
{
    if (minSamples < 3) minSamples = 3;
    if (!values || !timesMs) return NAN;

    // Pass 1: find first valid sample (time origin) and count valid samples
    size_t cnt = 0;
    uint32_t t0 = 0;
    for (size_t i = 0; i < n; i++) {
        if (std::isnan(values[i])) continue;
        if (cnt == 0) t0 = timesMs[i];
        cnt++;
    }
    if (cnt < minSamples) return NAN;

    // Pass 2: least squares, time in minutes since t0
    double sx = 0, sy = 0;
    for (size_t i = 0; i < n; i++) {
        if (std::isnan(values[i])) continue;
        sx += (double)(uint32_t)(timesMs[i] - t0) / 60000.0;
        sy += values[i];
    }
    double mx = sx / cnt, my = sy / cnt;
    double sxx = 0, sxy = 0;
    for (size_t i = 0; i < n; i++) {
        if (std::isnan(values[i])) continue;
        double dx = (double)(uint32_t)(timesMs[i] - t0) / 60000.0 - mx;
        sxx += dx * dx;
        sxy += dx * (values[i] - my);
    }
    if (sxx < 1e-9) return NAN;   // no time span
    return (float)(sxy / sxx);
}

}  // namespace safetycore
