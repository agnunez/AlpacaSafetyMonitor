// Native tests for SafetyCore (pure C++14, no Arduino).
#include <unity.h>
#include <math.h>
#include <stdint.h>
#include "SafetyCore.h"

using namespace safetycore;

void setUp(void) {}
void tearDown(void) {}

static MetricInput M(bool en, bool veto, float w, bool safe, bool valid)
{
    MetricInput m; m.enabled = en; m.veto = veto; m.weight = w; m.safe = safe; m.valid = valid;
    return m;
}

// ---- Magnus -------------------------------------------------------------
void test_dewpoint_reference()
{
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 9.26f, dewPoint(20.0f, 50.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, -1.44f, dewPoint(0.0f, 90.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, -14.44f, dewPoint(-10.0f, 70.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 25.0f, dewPoint(25.0f, 100.0f));
}
void test_dewpoint_invalid()
{
    TEST_ASSERT_TRUE(isnan(dewPoint(NAN, 50.0f)));
    TEST_ASSERT_TRUE(isnan(dewPoint(20.0f, NAN)));
    TEST_ASSERT_TRUE(isnan(dewPoint(-50.0f, 50.0f)));
    TEST_ASSERT_TRUE(isnan(dewPoint(61.0f, 50.0f)));
    TEST_ASSERT_TRUE(isnan(dewPoint(20.0f, 0.0f)));
}

// ---- Aggregate ----------------------------------------------------------
void test_veto_cloudy_sky_with_good_metrics_is_unsafe()
{
    MetricInput m[4] = { M(true,false,1,true,true), M(true,true,1,false,true),
                         M(true,false,1,true,true), M(true,false,1,true,true) };
    AggregateResult r = aggregate(m, 4);
    TEST_ASSERT_FALSE(r.safe);
    TEST_ASSERT_TRUE(r.vetoTripped);
}
void test_veto_sensor_failed_is_unsafe()
{
    MetricInput m[4] = { M(true,false,1,true,true), M(true,true,1,true,false),
                         M(true,false,1,true,true), M(true,false,1,true,true) };
    TEST_ASSERT_FALSE(aggregate(m, 4).safe);
}
void test_non_veto_failed_is_excluded()
{
    MetricInput m[4] = { M(true,false,1,true,true), M(true,true,1,true,true),
                         M(true,false,1,true,false), M(true,false,1,true,true) };
    AggregateResult r = aggregate(m, 4);
    TEST_ASSERT_TRUE(r.safe);
    TEST_ASSERT_EQUAL_UINT8(3, r.validCount);
}
void test_weighted_majority()
{
    MetricInput m[3] = { M(true,false,1,true,true), M(true,false,1,false,true), M(true,false,1,false,true) };
    TEST_ASSERT_FALSE(aggregate(m, 3).safe);           // 1/3
    MetricInput k[2] = { M(true,false,1,true,true), M(true,false,1,false,true) };
    TEST_ASSERT_FALSE(aggregate(k, 2).safe);           // exactly 0.5 is not > 0.5
    MetricInput j[2] = { M(true,false,0.75f,true,true), M(true,false,0.25f,false,true) };
    TEST_ASSERT_TRUE(aggregate(j, 2).safe);            // 0.75
}
void test_only_vetoes_valid_and_safe_is_safe()
{
    MetricInput m[3] = { M(true,true,1,true,true), M(true,false,1,true,false), M(false,false,1,false,false) };
    TEST_ASSERT_TRUE(aggregate(m, 3).safe);
}
void test_all_invalid_or_none_enabled_is_unsafe()
{
    MetricInput m[2] = { M(true,false,1,true,false), M(true,false,1,true,false) };
    TEST_ASSERT_FALSE(aggregate(m, 2).safe);
    MetricInput d[2] = { M(false,false,1,true,true), M(false,true,1,true,true) };
    TEST_ASSERT_FALSE(aggregate(d, 2).safe);
    TEST_ASSERT_FALSE(aggregate(d, 0).safe);
}
void test_weights_clamped()
{
    TEST_ASSERT_EQUAL_FLOAT(0.0f, clampWeight(-2.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, clampWeight(NAN));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, clampWeight(5.0f));
    TEST_ASSERT_EQUAL_FLOAT(0.3f, clampWeight(0.3f));
    // weight 5 (clamped to 1) vs weight 1: 1 safe, 1 unsafe => 0.5 => not safe
    MetricInput m[2] = { M(true,false,5,true,true), M(true,false,1,false,true) };
    TEST_ASSERT_FALSE(aggregate(m, 2).safe);
    // negative weight counts as 0: only the other metric counts
    MetricInput n[2] = { M(true,false,-3,false,true), M(true,false,1,true,true) };
    TEST_ASSERT_TRUE(aggregate(n, 2).safe);
}

// ---- Hysteresis ---------------------------------------------------------
void test_hysteresis_normal()
{
    TEST_ASSERT_FALSE(hysteresisStep(false, 7.0f, 8, 5, Direction::SafeAbove));
    TEST_ASSERT_TRUE (hysteresisStep(false, 9.0f, 8, 5, Direction::SafeAbove));
    TEST_ASSERT_TRUE (hysteresisStep(true,  6.0f, 8, 5, Direction::SafeAbove));
    TEST_ASSERT_FALSE(hysteresisStep(true,  4.0f, 8, 5, Direction::SafeAbove));
    TEST_ASSERT_TRUE (hysteresisStep(false, 60.0f, 70, 85, Direction::SafeBelow));
    TEST_ASSERT_FALSE(hysteresisStep(false, 80.0f, 70, 85, Direction::SafeBelow));
    TEST_ASSERT_TRUE (hysteresisStep(true,  80.0f, 70, 85, Direction::SafeBelow));
    TEST_ASSERT_FALSE(hysteresisStep(true,  90.0f, 70, 85, Direction::SafeBelow));
    TEST_ASSERT_FALSE(hysteresisStep(true,  NAN, 70, 85, Direction::SafeBelow));
}
void test_hysteresis_reversed_is_normalised()
{
    Thresholds t = normalizeThresholds(5, 8, Direction::SafeAbove);
    TEST_ASSERT_TRUE(t.swapped);
    TEST_ASSERT_EQUAL_FLOAT(8, t.arm);
    TEST_ASSERT_EQUAL_FLOAT(5, t.disarm);
    Thresholds u = normalizeThresholds(85, 70, Direction::SafeBelow);
    TEST_ASSERT_TRUE(u.swapped);
    TEST_ASSERT_EQUAL_FLOAT(70, u.arm);
    TEST_ASSERT_FALSE(normalizeThresholds(8, 5, Direction::SafeAbove).swapped);
    // No oscillation: constant value inside the (swapped) band keeps its state
    bool s = false; bool sw = false;
    for (int i = 0; i < 6; i++) s = hysteresisStep(s, 6.5f, 5, 8, Direction::SafeAbove, &sw);
    TEST_ASSERT_TRUE(sw);
    TEST_ASSERT_FALSE(s);
    s = true;
    for (int i = 0; i < 6; i++) s = hysteresisStep(s, 6.5f, 5, 8, Direction::SafeAbove, &sw);
    TEST_ASSERT_TRUE(s);
}

// ---- Trend --------------------------------------------------------------
void test_trend_linear_partial_buffer()
{
    // 4 samples, 30 s apart, +0.5 per sample => 1.0 per minute
    float v[4] = { 10.0f, 10.5f, 11.0f, 11.5f };
    uint32_t t[4] = { 1000, 31000, 61000, 91000 };
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, trendRatePerMin(v, t, 4));
}
void test_trend_ignores_nan()
{
    float v[6] = { 10.0f, NAN, 11.0f, NAN, 12.0f, 13.0f };
    uint32_t t[6] = { 0, 30000, 60000, 90000, 120000, 180000 };
    // valid points (0,10) (1,11) (2,12) (3,13) -> 1.0 / min
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, trendRatePerMin(v, t, 6));
}
void test_trend_insufficient_is_nan()
{
    float v[4] = { 1.0f, NAN, 2.0f, NAN };
    uint32_t t[4] = { 0, 1000, 60000, 90000 };
    TEST_ASSERT_TRUE(isnan(trendRatePerMin(v, t, 4)));      // 2 valid
    TEST_ASSERT_TRUE(isnan(trendRatePerMin(v, t, 0)));
    float w[3] = { 1.0f, 2.0f, 3.0f };
    uint32_t same[3] = { 5, 5, 5 };
    TEST_ASSERT_TRUE(isnan(trendRatePerMin(w, same, 3)));   // zero time span
}
void test_trend_wraparound_and_flat()
{
    float v[3] = { 5.0f, 5.0f, 5.0f };
    uint32_t t[3] = { 0xFFFFFF00u, 0x0000EA00u, 0x0001D400u };
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, trendRatePerMin(v, t, 3));
}

// ---- Transition delays --------------------------------------------------
static TransitionInput TI(bool safe, bool noData, float dt, float dOpen, float dClose)
{
    TransitionInput i; i.instantSafe = safe; i.noData = noData; i.deltaS = dt;
    i.delayToOpenS = dOpen; i.delayToCloseS = dClose;
    return i;
}
static TransitionTracker safeTracker()
{
    TransitionTracker t;
    t.step(TI(true, false, 1, 1200, 30));   // first evaluation with data initialises directly
    return t;
}

void test_aggregate_nodata_flag()
{
    MetricInput vetoInvalid[2] = { M(true,true,1,false,false), M(true,false,1,true,true) };
    TEST_ASSERT_TRUE(aggregate(vetoInvalid, 2).noData);
    MetricInput vetoUnsafe[2] = { M(true,true,1,false,true), M(true,false,1,true,true) };
    AggregateResult r = aggregate(vetoUnsafe, 2);
    TEST_ASSERT_TRUE(r.vetoTripped);
    TEST_ASSERT_FALSE(r.noData);                       // valid but unsafe veto: follows the delay
    MetricInput weightedInvalid[2] = { M(true,true,1,true,true), M(true,false,1,false,false) };
    TEST_ASSERT_FALSE(aggregate(weightedInvalid, 2).noData);   // non-veto invalid: not "lost"
    MetricInput none[1] = { M(false,false,1,true,true) };
    TEST_ASSERT_TRUE(aggregate(none, 1).noData);
    MetricInput allInvalid[2] = { M(true,false,1,false,false), M(true,false,1,false,false) };
    TEST_ASSERT_TRUE(aggregate(allInvalid, 2).noData);
}

void test_first_valid_evaluation_skips_open_delay()
{
    TransitionTracker t;
    t.step(TI(false, true, 3, 1200, 30));              // no data yet: stays Unsafe, not initialised
    TEST_ASSERT_TRUE(t.state == TransitionState::Unsafe);
    TEST_ASSERT_FALSE(t.initialized);
    t.step(TI(true, false, 3, 1200, 30));              // first data, safe: SAFE at once
    TEST_ASSERT_TRUE(t.state == TransitionState::Safe);
    TEST_ASSERT_TRUE(t.reportsSafe());
    TransitionTracker u;
    u.step(TI(false, false, 3, 1200, 30));             // first data, unsafe: Unsafe, no grace
    TEST_ASSERT_TRUE(u.state == TransitionState::Unsafe);
    u.step(TI(true, false, 3, 1200, 30));              // later transition uses the open delay
    TEST_ASSERT_TRUE(u.state == TransitionState::TransitioningToSafe);
}

void test_close_delay_blip_stays_safe()
{
    TransitionTracker t = safeTracker();
    TEST_ASSERT_TRUE(t.state == TransitionState::Safe);
    t.step(TI(false, false, 3, 0, 30));                // unsafe blip starts the grace period
    TEST_ASSERT_TRUE(t.state == TransitionState::TransitioningToUnsafe);
    TEST_ASSERT_TRUE(t.reportsSafe());
    t.step(TI(false, false, 10, 0, 30));               // 10 s < 30 s
    TEST_ASSERT_TRUE(t.reportsSafe());
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 20.0f, t.timeToCloseS);
    t.step(TI(true, false, 3, 0, 30));                 // back to safe: cancelled
    TEST_ASSERT_TRUE(t.state == TransitionState::Safe);
    TEST_ASSERT_TRUE(t.reportsSafe());
}

void test_close_delay_sustained_becomes_unsafe()
{
    TransitionTracker t = safeTracker();
    t.step(TI(false, false, 3, 0, 30));
    t.step(TI(false, false, 20, 0, 30));
    TEST_ASSERT_TRUE(t.reportsSafe());
    t.step(TI(false, false, 11, 0, 30));               // 31 s elapsed in total
    TEST_ASSERT_TRUE(t.state == TransitionState::Unsafe);
    TEST_ASSERT_FALSE(t.reportsSafe());
}

void test_close_delay_veto_invalid_is_immediate()
{
    TransitionTracker t = safeTracker();
    t.step(TI(false, true, 3, 0, 30));                 // veto sensor failed / no data
    TEST_ASSERT_TRUE(t.state == TransitionState::Unsafe);
    TEST_ASSERT_FALSE(t.reportsSafe());
    TransitionTracker u = safeTracker();               // data lost DURING the grace period
    u.step(TI(false, false, 3, 0, 30));
    TEST_ASSERT_TRUE(u.reportsSafe());
    u.step(TI(false, true, 3, 0, 30));
    TEST_ASSERT_TRUE(u.state == TransitionState::Unsafe);
    TEST_ASSERT_FALSE(u.reportsSafe());
}

void test_close_delay_zero_is_immediate()
{
    TransitionTracker t = safeTracker();
    t.step(TI(false, false, 3, 0, 0));
    TEST_ASSERT_TRUE(t.state == TransitionState::Unsafe);
    TransitionTracker n = safeTracker();
    n.step(TI(false, false, 3, 0, NAN));               // garbage delay => immediate (fail safe)
    TEST_ASSERT_TRUE(n.state == TransitionState::Unsafe);
}

void test_open_delay_symmetry()
{
    TransitionTracker t;
    t.step(TI(false, false, 1, 20, 30));               // initialised Unsafe
    t.step(TI(true, false, 3, 20, 30));
    TEST_ASSERT_TRUE(t.state == TransitionState::TransitioningToSafe);
    TEST_ASSERT_FALSE(t.reportsSafe());                // opening is not granted early
    t.step(TI(false, false, 3, 20, 30));               // conditions revert
    TEST_ASSERT_TRUE(t.state == TransitionState::Unsafe);
    t.step(TI(true, false, 3, 20, 30));
    t.step(TI(true, false, 10, 20, 30));
    TEST_ASSERT_FALSE(t.reportsSafe());
    t.step(TI(true, false, 11, 20, 30));               // 21 s >= 20 s
    TEST_ASSERT_TRUE(t.state == TransitionState::Safe);
    TEST_ASSERT_TRUE(t.reportsSafe());
    TransitionTracker z;
    z.step(TI(false, false, 1, 0, 30));
    z.step(TI(true, false, 3, 0, 30));                 // open delay 0: immediate
    TEST_ASSERT_TRUE(z.state == TransitionState::Safe);
}

int main(int argc, char** argv)
{
    (void)argc; (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_dewpoint_reference);
    RUN_TEST(test_dewpoint_invalid);
    RUN_TEST(test_veto_cloudy_sky_with_good_metrics_is_unsafe);
    RUN_TEST(test_veto_sensor_failed_is_unsafe);
    RUN_TEST(test_non_veto_failed_is_excluded);
    RUN_TEST(test_weighted_majority);
    RUN_TEST(test_only_vetoes_valid_and_safe_is_safe);
    RUN_TEST(test_all_invalid_or_none_enabled_is_unsafe);
    RUN_TEST(test_weights_clamped);
    RUN_TEST(test_hysteresis_normal);
    RUN_TEST(test_hysteresis_reversed_is_normalised);
    RUN_TEST(test_trend_linear_partial_buffer);
    RUN_TEST(test_trend_ignores_nan);
    RUN_TEST(test_trend_insufficient_is_nan);
    RUN_TEST(test_trend_wraparound_and_flat);
    RUN_TEST(test_aggregate_nodata_flag);
    RUN_TEST(test_first_valid_evaluation_skips_open_delay);
    RUN_TEST(test_close_delay_blip_stays_safe);
    RUN_TEST(test_close_delay_sustained_becomes_unsafe);
    RUN_TEST(test_close_delay_veto_invalid_is_immediate);
    RUN_TEST(test_close_delay_zero_is_immediate);
    RUN_TEST(test_open_delay_symmetry);
    return UNITY_END();
}
