// Native tests for SensorCore (pure C++14, no Arduino).
#include <unity.h>
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "SensorCore.h"

using namespace sensorcore;

void setUp(void) {}
void tearDown(void) {}

// ---- Measurement table ---------------------------------------------------
void test_table_round_trip()
{
    for (size_t i = 0; i < kMeasurementCount; i++) {
        const MeasurementInfo& e = kMeasurementTable[i];
        TEST_ASSERT_EQUAL_UINT(i, (size_t)e.m);
        Measurement m = Measurement::Count;
        TEST_ASSERT_TRUE(measurementFromProperty(e.property, m));
        TEST_ASSERT_TRUE(m == e.m);
        TEST_ASSERT_EQUAL_STRING(e.property, measurementInfo(m).property);
        TEST_ASSERT_NOT_NULL(e.jsonKey);
        TEST_ASSERT_NOT_NULL(e.unit);
    }
}

void test_table_lookup_case_insensitive_and_unknown()
{
    Measurement m = Measurement::Count;
    TEST_ASSERT_TRUE(measurementFromProperty("SkyQuality", m));
    TEST_ASSERT_TRUE(m == Measurement::SkyQuality);
    TEST_ASSERT_TRUE(measurementFromProperty("STARFWHM", m));
    TEST_ASSERT_TRUE(m == Measurement::StarFWHM);
    TEST_ASSERT_TRUE(measurementFromProperty("DewPoint", m));
    TEST_ASSERT_TRUE(m == Measurement::DewPoint);
    TEST_ASSERT_FALSE(measurementFromProperty("Foo", m));
    TEST_ASSERT_FALSE(measurementFromProperty("", m));
    TEST_ASSERT_FALSE(measurementFromProperty("skyqualityx", m));
    TEST_ASSERT_FALSE(measurementFromProperty("skyqualit", m));
    TEST_ASSERT_FALSE(measurementFromProperty(nullptr, m));
}

void test_table_keys_unique()
{
    for (size_t i = 0; i < kMeasurementCount; i++)
        for (size_t j = i + 1; j < kMeasurementCount; j++) {
            TEST_ASSERT_TRUE(strcmp(kMeasurementTable[i].property, kMeasurementTable[j].property) != 0);
            TEST_ASSERT_TRUE(strcmp(kMeasurementTable[i].jsonKey, kMeasurementTable[j].jsonKey) != 0);
        }
    TEST_ASSERT_TRUE(kMeasurementCount <= 32);
}

// ---- Health tracker ------------------------------------------------------
void test_health_transitions()
{
    SensorHealthTracker t;
    TEST_ASSERT_TRUE(t.state() == HealthState::OK);
    TEST_ASSERT_FALSE(t.hasData());
    t.onSuccess(1000);
    TEST_ASSERT_TRUE(t.hasData());
    TEST_ASSERT_TRUE(t.state() == HealthState::OK);
    t.onFailure();
    TEST_ASSERT_TRUE(t.state() == HealthState::DEGRADED);
    for (int i = 0; i < 3; i++) t.onFailure();      // 4 failures
    TEST_ASSERT_TRUE(t.state() == HealthState::DEGRADED);
    t.onFailure();                                   // 5th
    TEST_ASSERT_TRUE(t.state() == HealthState::FAILED);
    TEST_ASSERT_EQUAL_UINT(5, t.consecutiveFailures());
    t.onSuccess(5000);
    TEST_ASSERT_TRUE(t.state() == HealthState::OK);
    TEST_ASSERT_EQUAL_UINT32(5000, t.lastSuccessMs());
}

void test_health_reconnect_clears_failures_keeps_data()
{
    SensorHealthTracker t;
    t.onSuccess(10);
    for (int i = 0; i < 5; i++) t.onFailure();
    t.onReconnected();
    TEST_ASSERT_TRUE(t.state() == HealthState::OK);
    TEST_ASSERT_TRUE(t.hasData());
}

void test_reconnect_backoff()
{
    SensorHealthTracker t;
    TEST_ASSERT_FALSE(t.reconnectDue(5000));     // first attempt only after 10 s (last attempt = 0)
    TEST_ASSERT_TRUE(t.reconnectDue(10000));
    TEST_ASSERT_FALSE(t.reconnectDue(10001));
    TEST_ASSERT_FALSE(t.reconnectDue(19999));
    TEST_ASSERT_TRUE(t.reconnectDue(20000));
}

void test_reconnect_backoff_millis_wrap()
{
    SensorHealthTracker t;
    TEST_ASSERT_TRUE(t.reconnectDue(0xFFFFFFF0u));
    TEST_ASSERT_FALSE(t.reconnectDue(0xFFFFFFF0u + 5000u));
    TEST_ASSERT_FALSE(t.reconnectDue(0x00000100u));            // wrapped, 0x110 ms later
    TEST_ASSERT_TRUE(t.reconnectDue(0xFFFFFFF0u + 10000u));    // wrapped, 10 s later
}

void test_stale_and_age_near_wrap()
{
    SensorHealthTracker t;
    TEST_ASSERT_TRUE(t.isStale(100, 60000));                   // no data -> stale
    t.onSuccess(0xFFFFFF00u);
    TEST_ASSERT_EQUAL_UINT32(0x200u, t.ageMs(0x100u));
    TEST_ASSERT_FALSE(t.isStale(0x100u, 60000));
    TEST_ASSERT_TRUE(t.isStale(0xFFFFFF00u + 60001u, 60000));
    TEST_ASSERT_FALSE(t.isStale(0xFFFFFF00u + 60000u, 60000));
}

void test_in_range()
{
    TEST_ASSERT_TRUE(inRange(0.0f, -1.0f, 1.0f));
    TEST_ASSERT_TRUE(inRange(1.0f, -1.0f, 1.0f));
    TEST_ASSERT_FALSE(inRange(1.1f, -1.0f, 1.0f));
    TEST_ASSERT_FALSE(inRange(NAN, -1.0f, 1.0f));
}

// ---- Provider selection --------------------------------------------------
static ProviderInfo P(Measurement m, bool healthy, bool hasValue, uint32_t age)
{
    ProviderInfo p; p.provides = measurementBit(m); p.healthy = healthy; p.hasValue = hasValue; p.ageMs = age;
    return p;
}

void test_select_first_healthy_with_value()
{
    ProviderInfo l[3] = {
        P(Measurement::Temperature, false, true, 10),   // unhealthy
        P(Measurement::Temperature, true,  false, 10),  // no value
        P(Measurement::Temperature, true,  true,  10),
    };
    TEST_ASSERT_EQUAL_INT(2, selectProvider(l, 3, Measurement::Temperature));
    l[0].healthy = true; l[0].hasValue = true;
    TEST_ASSERT_EQUAL_INT(0, selectProvider(l, 3, Measurement::Temperature));   // registration order = priority
}

void test_select_other_measurement_and_none()
{
    ProviderInfo l[2] = { P(Measurement::Temperature, true, true, 0), P(Measurement::SkyQuality, true, true, 0) };
    TEST_ASSERT_EQUAL_INT(1, selectProvider(l, 2, Measurement::SkyQuality));
    TEST_ASSERT_EQUAL_INT(-1, selectProvider(l, 2, Measurement::Humidity));
    TEST_ASSERT_EQUAL_INT(-1, selectProvider(l, 0, Measurement::Temperature));
}

void test_select_none_healthy()
{
    ProviderInfo l[2] = { P(Measurement::Temperature, false, true, 0), P(Measurement::Temperature, false, true, 0) };
    TEST_ASSERT_EQUAL_INT(-1, selectProvider(l, 2, Measurement::Temperature));
}

void test_select_stale_not_fresh()
{
    ProviderInfo l[2] = { P(Measurement::Temperature, true, true, 70000), P(Measurement::Temperature, true, true, 1000) };
    TEST_ASSERT_EQUAL_INT(1, selectProvider(l, 2, Measurement::Temperature, 60000));
    l[1].ageMs = 61000;
    TEST_ASSERT_EQUAL_INT(-1, selectProvider(l, 2, Measurement::Temperature, 60000));
    TEST_ASSERT_EQUAL_INT(0, selectProvider(l, 2, Measurement::Temperature));        // no limit
}

void test_select_multi_bit_provider()
{
    ProviderInfo l[1];
    l[0].provides = measurementBit(Measurement::SkyBrightness) | measurementBit(Measurement::SkyQuality);
    l[0].healthy = true; l[0].hasValue = true; l[0].ageMs = 0;
    TEST_ASSERT_EQUAL_INT(0, selectProvider(l, 1, Measurement::SkyQuality));
    TEST_ASSERT_EQUAL_INT(0, selectProvider(l, 1, Measurement::SkyBrightness));
    TEST_ASSERT_EQUAL_INT(-1, selectProvider(l, 1, Measurement::Pressure));
}

// ---- SQM -----------------------------------------------------------------
static float refSqm(double lux, double off) { return (float)(log10(lux / 108000.0) / -0.4 + off); }

void test_sqm_typical()
{
    TEST_ASSERT_FLOAT_WITHIN(0.001f, refSqm(0.001, 0.0), sqmFromLux(0.001f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 20.08f, sqmFromLux(0.001f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, refSqm(0.0004, 0.0), sqmFromLux(0.0004f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, sqmFromLux(108000.0f, 0.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, refSqm(0.001, 0.35), sqmFromLux(0.001f, 0.35f));
}

void test_sqm_invalid()
{
    TEST_ASSERT_TRUE(isnan(sqmFromLux(0.0f, 0.0f)));
    TEST_ASSERT_TRUE(isnan(sqmFromLux(-1.0f, 0.0f)));
    TEST_ASSERT_TRUE(isnan(sqmFromLux(NAN, 0.0f)));
    TEST_ASSERT_TRUE(isnan(sqmFromLux(INFINITY, 0.0f)));
    TEST_ASSERT_TRUE(isnan(sqmFromLux(1.0f, 0.0f, true)));      // saturated
    TEST_ASSERT_FALSE(isnan(sqmFromLux(1.0f, 0.0f, false)));
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_table_round_trip);
    RUN_TEST(test_table_lookup_case_insensitive_and_unknown);
    RUN_TEST(test_table_keys_unique);
    RUN_TEST(test_health_transitions);
    RUN_TEST(test_health_reconnect_clears_failures_keeps_data);
    RUN_TEST(test_reconnect_backoff);
    RUN_TEST(test_reconnect_backoff_millis_wrap);
    RUN_TEST(test_stale_and_age_near_wrap);
    RUN_TEST(test_in_range);
    RUN_TEST(test_select_first_healthy_with_value);
    RUN_TEST(test_select_other_measurement_and_none);
    RUN_TEST(test_select_none_healthy);
    RUN_TEST(test_select_stale_not_fresh);
    RUN_TEST(test_select_multi_bit_provider);
    RUN_TEST(test_sqm_typical);
    RUN_TEST(test_sqm_invalid);
    return UNITY_END();
}
