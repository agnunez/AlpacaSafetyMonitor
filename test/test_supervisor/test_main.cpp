// Native (host) tests for RoofSupervisor and the snapshot pre-checks. C++14, no Arduino.
#include <unity.h>
#include <stdint.h>
#include <string.h>
#include "RoofSupervisor.h"
#include "RoofSnapshot.h"

#define TEST(name) \
    static void body_##name(uint32_t t0); \
    static void name##_n() { body_##name(1000u); } \
    static void name##_w() { body_##name(0xFFFFFFFFu - 5000u); } \
    static void body_##name(uint32_t t0)
#define RUN2(name) do { RUN_TEST(name##_n); RUN_TEST(name##_w); } while (0)

static RoofParams defParams()
{
    RoofParams p;
    p.driver_type = DriverType::HBridge;
    p.stale_safety_ms = 30000;
    p.boot_grace_ms = 90000;
    p.supervisor_backoff_ms = 60000;
    p.supervisor_max_attempts = 3;
    return p;
}

struct Rig {
    RoofSupervisor sup;
    SupervisorInput in;
    SupervisorOutput out;
    uint32_t t0;
    int closeReqs = 0;
    int alarmRaised = 0, alarmCleared = 0;

    explicit Rig(uint32_t start, RoofParams p = defParams()) : t0(start) {
        sup.setParams(p);
        sup.begin(start);
        in.now = start;
        in.status = ShutterStatus::Open;
        in.verdict = SafetyIn::Unknown;
    }
    // advance time; keeps the verdict "fresh" when refresh is true
    void step(uint32_t ms, bool refresh = true, uint32_t dt = 100) {
        for (uint32_t i = 0; i < ms; i += dt) {
            in.now += dt;
            if (refresh && in.verdict != SafetyIn::Unknown) in.verdictUpdatedMs = in.now;
            out = sup.evaluate(in);
            if (out.requestClose) closeReqs++;
            if (out.alarmRaised) alarmRaised++;
            if (out.alarmCleared) alarmCleared++;
        }
    }
    void setVerdict(SafetyIn v) { in.verdict = v; in.verdictUpdatedMs = in.now; }
};

#define ST(x) ((int)ShutterStatus::x)

void setUp(void) {}
void tearDown(void) {}

TEST(boot_grace_no_close) {
    Rig r(t0);
    r.step(89000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    TEST_ASSERT_EQUAL((int)EffSafety::Unknown, (int)r.out.eff);
}

TEST(unknown_after_grace_closes) {
    Rig r(t0);
    r.step(91000);
    TEST_ASSERT_TRUE(r.closeReqs > 0);
    TEST_ASSERT_EQUAL((int)EffSafety::Unsafe, (int)r.out.eff);
}

TEST(unsafe_verdict_during_grace_closes) {
    Rig r(t0);
    r.step(5000);
    r.setVerdict(SafetyIn::Unsafe);
    r.step(200);
    TEST_ASSERT_TRUE(r.closeReqs > 0);
}

TEST(safe_verdict_no_close) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Safe);
    r.step(200000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    TEST_ASSERT_EQUAL((int)EffSafety::Safe, (int)r.out.eff);
}

TEST(unsafe_open_requests_close_and_states) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Open;
    r.step(300);
    TEST_ASSERT_TRUE(r.closeReqs > 0);
    int n = r.closeReqs;
    r.in.status = ShutterStatus::Opening;
    r.step(300);
    TEST_ASSERT_TRUE(r.closeReqs > n);
    n = r.closeReqs;
    r.in.status = ShutterStatus::Closing;
    r.step(5000);
    TEST_ASSERT_EQUAL(n, r.closeReqs);
    r.in.status = ShutterStatus::Closed;
    r.step(5000);
    TEST_ASSERT_EQUAL(n, r.closeReqs);
}

TEST(override_blocks_close) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.overrideActive = true;
    r.step(100000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    r.in.overrideActive = false;
    r.step(200);
    TEST_ASSERT_TRUE(r.closeReqs > 0);
}

TEST(stale_snapshot_closes) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Safe);
    r.step(1000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    r.step(29000, false);                       // verdict not refreshed for 30 s
    TEST_ASSERT_EQUAL(0, r.closeReqs);          // exactly at the limit is still fresh
    r.step(1500, false);
    TEST_ASSERT_TRUE(r.closeReqs > 0);
    TEST_ASSERT_EQUAL((int)EffSafety::Unsafe, (int)r.out.eff);
    TEST_ASSERT_TRUE(r.out.safetyAgeMs > 30000);
}

TEST(snapshot_from_the_future_is_fresh) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Safe);
    r.in.verdictUpdatedMs = r.in.now + 5;       // written right after now was sampled
    r.out = r.sup.evaluate(r.in);
    TEST_ASSERT_EQUAL((int)EffSafety::Safe, (int)r.out.eff);
    TEST_ASSERT_EQUAL(0, (int)r.out.safetyAgeMs);
}

TEST(overcurrent_one_retry_then_alarm) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::DriverFault;
    r.in.fault = DriverFault::Overcurrent;
    r.step(59000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    TEST_ASSERT_FALSE(r.out.alarm);
    r.step(2000);
    TEST_ASSERT_EQUAL(1, r.closeReqs);
    // the retry: roof drives (Closing) then faults again
    r.in.status = ShutterStatus::Closing; r.in.cause = ErrorCause::None;
    r.step(1000);
    r.in.status = ShutterStatus::Error; r.in.cause = ErrorCause::DriverFault;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmRaised);
    TEST_ASSERT_EQUAL_STRING_LEN("ALARM:", r.sup.alarmReason(), 6);
    r.step(300000);
    TEST_ASSERT_EQUAL(1, r.closeReqs);           // never again
    TEST_ASSERT_EQUAL(1, r.alarmRaised);
}

TEST(other_driver_fault_alarm_no_retry) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::DriverFault;
    r.in.fault = DriverFault::SenseSaturated;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    r.step(200000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
}

static void immediateAlarm(uint32_t t0, ErrorCause c)
{
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = c;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmRaised);
    r.step(300000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
}

TEST(plausibility_alarm_no_retry)   { immediateAlarm(t0, ErrorCause::Plausibility); }
TEST(both_endstops_alarm_no_retry)  { immediateAlarm(t0, ErrorCause::BothEndstops); }
TEST(stop_pressed_alarm_no_retry)   { immediateAlarm(t0, ErrorCause::StopPressed); }

TEST(timeout_three_retries_then_alarm) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::Timeout;
    uint32_t tStart = r.in.now;
    uint32_t reqTimes[4]; int n = 0;
    for (int round = 0; round < 3; round++) {
        int before = r.closeReqs;
        while (r.closeReqs == before) {
            r.step(100);
            TEST_ASSERT_FALSE(r.out.alarm);
            TEST_ASSERT_TRUE((uint32_t)(r.in.now - tStart) < 400000u);
        }
        reqTimes[n++] = r.in.now;
        // roof closes for 20 s then times out again
        r.in.status = ShutterStatus::Closing; r.in.cause = ErrorCause::None;
        r.step(20000);
        r.in.status = ShutterStatus::Error; r.in.cause = ErrorCause::Timeout;
        r.step(100);
    }
    TEST_ASSERT_EQUAL(3, r.closeReqs);
    TEST_ASSERT_TRUE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmRaised);
    // first retry after one backoff, later ones one backoff after the previous failure
    TEST_ASSERT_TRUE((uint32_t)(reqTimes[0] - tStart) >= 60000u);
    TEST_ASSERT_TRUE((uint32_t)(reqTimes[1] - reqTimes[0]) >= 80000u);
    TEST_ASSERT_TRUE((uint32_t)(reqTimes[2] - reqTimes[1]) >= 80000u);
    r.step(300000);
    TEST_ASSERT_EQUAL(3, r.closeReqs);
}

TEST(boot_position_unknown_closes_at_once_then_retries) {
    Rig r(t0);
    r.step(91000);                                // grace over, verdict still unknown -> unsafe
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::Unknown;
    int before = r.closeReqs;
    r.step(200);
    TEST_ASSERT_EQUAL(before + 1, r.closeReqs);   // immediate first attempt
    r.in.status = ShutterStatus::Closing; r.in.cause = ErrorCause::None;
    r.step(1000);
    r.in.status = ShutterStatus::Error; r.in.cause = ErrorCause::Timeout;
    r.step(59000);
    TEST_ASSERT_EQUAL(before + 1, r.closeReqs);
    r.step(2000);
    TEST_ASSERT_EQUAL(before + 2, r.closeReqs);
}

TEST(safe_again_resets_counters_and_alarm) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::Plausibility;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    r.setVerdict(SafetyIn::Safe);
    r.step(200);
    TEST_ASSERT_FALSE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmCleared);
    // counters reset: a timeout episode gets its full 3 attempts again
    r.setVerdict(SafetyIn::Unsafe);
    r.in.cause = ErrorCause::Timeout;
    r.step(61000);
    TEST_ASSERT_EQUAL(1, r.closeReqs);
    TEST_ASSERT_EQUAL(1, (int)r.sup.attempts());
    r.setVerdict(SafetyIn::Safe);
    r.step(200);
    TEST_ASSERT_EQUAL(0, (int)r.sup.attempts());
}

TEST(closed_resets_alarm) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::BothEndstops;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    r.in.status = ShutterStatus::Closed; r.in.cause = ErrorCause::None;
    r.step(200);
    TEST_ASSERT_FALSE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmCleared);
}

TEST(manual_recovery_clears_alarm) {
    Rig r(t0);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::StopPressed;
    r.step(200);
    TEST_ASSERT_TRUE(r.out.alarm);
    r.sup.manualRecovery();
    r.in.status = ShutterStatus::Closing; r.in.cause = ErrorCause::None;
    r.step(100);
    TEST_ASSERT_FALSE(r.out.alarm);
    TEST_ASSERT_EQUAL(1, r.alarmCleared);
}

TEST(no_driver_no_actions) {
    RoofParams p = defParams(); p.driver_type = DriverType::None;
    Rig r(t0, p);
    r.setVerdict(SafetyIn::Unsafe);
    r.in.status = ShutterStatus::Error;
    r.in.cause = ErrorCause::Unconfigured;
    r.step(300000);
    TEST_ASSERT_EQUAL(0, r.closeReqs);
    TEST_ASSERT_FALSE(r.out.alarm);
    TEST_ASSERT_EQUAL((int)EffSafety::Unsafe, (int)r.out.eff);
}

TEST(precheck_results) {
    RoofSnapshot s;
    s.driverType = DriverType::HBridge;
    s.canStop = true;
    s.status = ShutterStatus::Closed;
    s.eff = EffSafety::Safe;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)RoofPrecheck::open(s));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::NoOp, (int)RoofPrecheck::close(s));
    s.eff = EffSafety::Unknown;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::BlockedBySafety, (int)RoofPrecheck::open(s));
    s.overrideActive = true;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)RoofPrecheck::open(s));
    s.overrideActive = false;
    s.status = ShutterStatus::Open;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)RoofPrecheck::close(s));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::NoOp, (int)RoofPrecheck::abort(s));
    s.status = ShutterStatus::Closing; s.moving = true;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)RoofPrecheck::abort(s));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Busy, (int)RoofPrecheck::clearError(s));
    s.canStop = false;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::NotSupported, (int)RoofPrecheck::abort(s));
    s.stopHeld = true;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)RoofPrecheck::close(s));
    s.stopHeld = false; s.endstopOpen = s.endstopClosed = true; s.moving = false;
    s.status = ShutterStatus::Error;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)RoofPrecheck::open(s));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)RoofPrecheck::clearError(s));
    s.driverType = DriverType::None;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::HardwareNotConfigured, (int)RoofPrecheck::close(s));
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN2(boot_grace_no_close);
    RUN2(unknown_after_grace_closes);
    RUN2(unsafe_verdict_during_grace_closes);
    RUN2(safe_verdict_no_close);
    RUN2(unsafe_open_requests_close_and_states);
    RUN2(override_blocks_close);
    RUN2(stale_snapshot_closes);
    RUN2(snapshot_from_the_future_is_fresh);
    RUN2(overcurrent_one_retry_then_alarm);
    RUN2(other_driver_fault_alarm_no_retry);
    RUN2(plausibility_alarm_no_retry);
    RUN2(both_endstops_alarm_no_retry);
    RUN2(stop_pressed_alarm_no_retry);
    RUN2(timeout_three_retries_then_alarm);
    RUN2(boot_position_unknown_closes_at_once_then_retries);
    RUN2(safe_again_resets_counters_and_alarm);
    RUN2(closed_resets_alarm);
    RUN2(manual_recovery_clears_alarm);
    RUN2(no_driver_no_actions);
    RUN2(precheck_results);
    return UNITY_END();
}
