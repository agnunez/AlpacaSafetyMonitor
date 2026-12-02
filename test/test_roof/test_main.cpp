// Native (host) tests for the pure roof state machine. C++14, no Arduino.
#include <unity.h>
#include <stdint.h>
#include <string.h>
#include "RoofStateMachine.h"

struct FakeDriver : IRoofDriver {
    bool canStop = true, canRetry = true;
    DriverFault flt = DriverFault::None;
    int openCalls = 0, closeCalls = 0, stopCalls = 0, estopCalls = 0;
    DriveCmd current = DriveCmd::Stop;
    uint32_t lastOpenT = 0, lastCloseT = 0, lastStopT = 0;
    bool begin() override { return true; }
    void drive(DriveCmd c, uint32_t now) override {
        current = c;
        if (c == DriveCmd::Open)  { openCalls++;  lastOpenT = now; }
        if (c == DriveCmd::Close) { closeCalls++; lastCloseT = now; }
        if (c == DriveCmd::Stop)  { stopCalls++;  lastStopT = now; }
    }
    void emergencyStop() override { estopCalls++; current = DriveCmd::Stop; }
    void update(uint32_t) override {}
    bool canStopMidTravel() const override { return canStop; }
    bool canRetryAfterTimeout() const override { return canRetry; }
    DriverFault fault() const override { return flt; }
    void clearFault() override { flt = DriverFault::None; }
    const char* name() const override { return "fake"; }
};

struct FakeIO : IRoofIO {
    bool eo = false, ec = false, bo = false, bc = false, bs = false, beacon = false;
    bool readEndstopOpen() override { return eo; }
    bool readEndstopClosed() override { return ec; }
    bool readButtonOpen() override { return bo; }
    bool readButtonClose() override { return bc; }
    bool readButtonStop() override { return bs; }
    void setBeacon(bool on) override { beacon = on; }
};

static RoofParams defParams()
{
    RoofParams p;
    p.driver_type = DriverType::HBridge;
    p.move_timeout_ms = 60000;
    p.reversal_ms = 1500;
    p.debounce_ms = 40;
    p.retry_pause_ms = 1500;
    p.prewarn_ms = 3000;
    p.min_travel_ms = 5000;
    p.endstop_release_ms = 5000;
    p.override_expiry_ms = 1800000;
    return p;
}

struct Rig {
    FakeDriver d;
    FakeIO io;
    RoofParams p;
    RoofStateMachine sm;
    uint32_t t;
    bool safe = true;
    int changes = 0;
    int persisted = -1;
    Rig(uint32_t t0, const RoofParams& pp) : p(pp), sm(d, io, pp), t(t0) {
        sm.setIsSafe([this]() { return safe; });
        sm.setOnChange([this](ShutterStatus, const char*) { changes++; });
        sm.setOnPersist([this](ShutterStatus s) { persisted = (int)s; });
    }
    Rig(uint32_t t0) : Rig(t0, defParams()) {}
    void boot(bool eo, bool ec) { io.eo = eo; io.ec = ec; sm.begin(t); }
    void step(uint32_t ms, uint32_t dt = 10) {
        for (uint32_t i = 0; i < ms; i += dt) { t += dt; sm.update(t); }
    }
    // accept an open command and run through the pre-move warning until the motor is driven
    void startOpening() {
        TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)sm.open(t));
        step(3100);
    }
};

#define TEST(name) \
    static void body_##name(uint32_t t0); \
    static void name##_n() { body_##name(1000u); } \
    static void name##_w() { body_##name(0xFFFFFFFFu - 1000u); } \
    static void body_##name(uint32_t t0)
#define RUN2(name) do { RUN_TEST(name##_n); RUN_TEST(name##_w); } while (0)

#define ST(x) ((int)ShutterStatus::x)

void setUp(void) {}
void tearDown(void) {}

TEST(boot_neither_is_error) {
    Rig r(t0); r.boot(false, false);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL_STRING("position unknown", r.sm.lastReason());
    r.sm.setBootHint(2);   // hint is for logging only
    r.step(1000);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
}

TEST(boot_closed) {
    Rig r(t0); r.boot(false, true);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
    TEST_ASSERT_EQUAL(ST(Closed), r.persisted);
    r.step(2000);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
    TEST_ASSERT_FALSE(r.io.beacon);
}

TEST(open_blocked_when_unsafe) {
    Rig r(t0); r.boot(false, true); r.safe = false;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::BlockedBySafety, (int)r.sm.open(r.t));
    r.step(5000);
    TEST_ASSERT_EQUAL(0, r.d.openCalls);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
}

TEST(override_allows_open_and_expires) {
    Rig r(t0); r.boot(false, true); r.safe = false;
    r.sm.setOverride(true, r.t);
    TEST_ASSERT_TRUE(r.sm.overrideActive(r.t));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.open(r.t));
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    r.sm.abort();
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    r.step(1700000, 1000);
    TEST_ASSERT_TRUE(r.sm.overrideActive(r.t));
    r.step(200000, 1000);
    TEST_ASSERT_FALSE(r.sm.overrideActive(r.t));
    r.io.ec = true; r.io.eo = false;
    r.sm.clearError(); r.step(100);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
    TEST_ASSERT_EQUAL((int)DomeCommandResult::BlockedBySafety, (int)r.sm.open(r.t));
}

TEST(prewarn_delays_drive_and_beacon_on) {
    Rig r(t0); r.boot(false, true);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.open(r.t));
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());   // pending only; applied by update()
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    TEST_ASSERT_TRUE(r.io.beacon);
    r.step(2500);
    TEST_ASSERT_EQUAL(0, r.d.openCalls);
    TEST_ASSERT_TRUE(r.io.beacon);
    r.step(600);
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
    TEST_ASSERT_TRUE(r.io.beacon);
}

TEST(normal_open) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(6000);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    r.io.eo = true;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Open), (int)r.sm.status());
    TEST_ASSERT_FALSE(r.io.beacon);
    TEST_ASSERT_TRUE(r.d.current == DriveCmd::Stop);
    TEST_ASSERT_EQUAL(ST(Open), r.persisted);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::NoOp, (int)r.sm.open(r.t));
}

TEST(travel_too_fast_is_error) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(500);
    r.io.eo = true;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_TRUE(r.d.estopCalls > 0);
    TEST_ASSERT_FALSE(r.io.beacon);
}

TEST(start_endstop_not_released) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.step(4000);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    r.step(1500);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL_STRING("start endstop not released", r.sm.lastReason());
}

TEST(opposite_endstop_while_idle) {
    Rig r(t0); r.boot(false, true);
    r.io.ec = false;           // roof lifted off closed switch (no state change)
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
    r.io.eo = true;            // but open switch asserts
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
}

TEST(both_endstops_error_and_refuse) {
    Rig r(t0); r.boot(false, true);
    r.io.eo = true;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)r.sm.open(r.t));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)r.sm.close(r.t));
    r.step(10000);
    TEST_ASSERT_EQUAL(0, r.d.openCalls + r.d.closeCalls);
}

TEST(timeout_retry_then_error_hbridge) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(59000);
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
    r.step(2000);              // timeout -> stop, retry pause
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    TEST_ASSERT_TRUE(r.d.stopCalls >= 1);
    TEST_ASSERT_TRUE(r.d.current == DriveCmd::Stop);
    TEST_ASSERT_TRUE(r.io.beacon);
    r.step(1700);
    TEST_ASSERT_EQUAL(2, r.d.openCalls);
    r.step(61000);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL(2, r.d.openCalls);
    TEST_ASSERT_FALSE(r.io.beacon);
}

TEST(timeout_no_retry_gate) {
    Rig r(t0); r.d.canRetry = false; r.d.canStop = false;
    r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(61000);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
}

TEST(reverse_during_retry_pause_respects_deadtime) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(60500);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    uint32_t stopT = r.d.lastStopT;
    TEST_ASSERT_EQUAL(0, r.d.closeCalls);
    r.step(300);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.close(r.t));
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Closing), (int)r.sm.status());
    TEST_ASSERT_EQUAL(0, r.d.closeCalls);
    r.step(2000);
    TEST_ASSERT_EQUAL(1, r.d.closeCalls);
    TEST_ASSERT_TRUE((uint32_t)(r.d.lastCloseT - stopT) >= 1500u);
    TEST_ASSERT_EQUAL(1, r.d.openCalls);   // no automatic re-open
}

TEST(driver_fault_error_no_retry) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(1000);
    r.d.flt = DriverFault::Overcurrent;
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_TRUE(r.d.estopCalls > 0);
    r.step(130000);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
    TEST_ASSERT_TRUE(r.d.flt == DriverFault::Overcurrent);
    // explicit user command clears the fault and starts a new attempt
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.open(r.t));
    r.step(100);
    TEST_ASSERT_TRUE(r.d.flt == DriverFault::None);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
}

TEST(stop_button) {
    RoofParams p = defParams(); p.button_stop_enabled = true;
    Rig r(t0, p); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(500);
    int e0 = r.d.estopCalls;
    r.io.bs = true;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL_STRING("STOP pressed", r.sm.lastReason());
    TEST_ASSERT_TRUE(r.d.estopCalls > e0);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)r.sm.open(r.t));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Faulted, (int)r.sm.close(r.t));
    r.step(5000);
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
    r.io.bs = false;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());   // stays in Error until explicit command
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.close(r.t));
}

TEST(abort_not_supported_for_gate) {
    Rig r(t0); r.d.canStop = false; r.d.canRetry = false;
    r.boot(false, true);
    r.startOpening();
    TEST_ASSERT_EQUAL((int)DomeCommandResult::NotSupported, (int)r.sm.abort());
    r.io.ec = false;
    r.step(500);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
}

TEST(abort_stoppable) {
    Rig r(t0); r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.abort());
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL_STRING("aborted", r.sm.lastReason());
    TEST_ASSERT_TRUE(r.d.current == DriveCmd::Stop);
}

TEST(driver_none_not_configured) {
    RoofParams p = defParams(); p.driver_type = DriverType::None;
    Rig r(t0, p); r.boot(false, true);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    TEST_ASSERT_EQUAL_STRING("unconfigured", r.sm.lastReason());
    TEST_ASSERT_EQUAL((int)DomeCommandResult::HardwareNotConfigured, (int)r.sm.open(r.t));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::HardwareNotConfigured, (int)r.sm.close(r.t));
    TEST_ASSERT_EQUAL((int)DomeCommandResult::HardwareNotConfigured, (int)r.sm.abort());
    r.step(1000);
    TEST_ASSERT_EQUAL(0, r.d.openCalls + r.d.closeCalls);
}

TEST(clear_error_rederives) {
    Rig r(t0); r.boot(false, false);
    TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
    r.io.eo = true;
    r.step(100);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.clearError());
    r.step(100);
    TEST_ASSERT_EQUAL(ST(Open), (int)r.sm.status());
}

TEST(local_open_button_rising_edge) {
    RoofParams p = defParams(); p.button_open_enabled = true; p.button_close_enabled = true;
    Rig r(t0, p); r.boot(false, true);
    r.io.bo = true;
    r.step(200);
    TEST_ASSERT_EQUAL(ST(Opening), (int)r.sm.status());
    r.step(3200);
    TEST_ASSERT_EQUAL(1, r.d.openCalls);
}

TEST(local_open_button_blocked_by_safety) {
    RoofParams p = defParams(); p.button_open_enabled = true;
    Rig r(t0, p); r.boot(false, true); r.safe = false;
    r.io.bo = true;
    r.step(4000);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
    TEST_ASSERT_EQUAL(0, r.d.openCalls);
}

TEST(button_held_at_boot_does_not_move) {
    RoofParams p = defParams(); p.button_open_enabled = true;
    Rig r(t0, p); r.io.bo = true; r.boot(false, true);
    r.step(5000);
    TEST_ASSERT_EQUAL(ST(Closed), (int)r.sm.status());
}

TEST(gate_reverse_midtravel_no_deadtime) {
    Rig r(t0); r.d.canStop = false; r.d.canRetry = false;
    r.boot(false, true);
    r.startOpening();
    r.io.ec = false;
    r.step(1000);
    TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.close(r.t));
    r.step(100);
    TEST_ASSERT_EQUAL(1, r.d.closeCalls);
    TEST_ASSERT_EQUAL(ST(Closing), (int)r.sm.status());
}

TEST(error_causes) {
    {   // position unknown at boot
        Rig r(t0); r.boot(false, false);
        TEST_ASSERT_EQUAL((int)ErrorCause::Unknown, (int)r.sm.errorCause());
    }
    {   // both endstops at boot
        Rig r(t0); r.boot(true, true);
        TEST_ASSERT_EQUAL((int)ErrorCause::BothEndstops, (int)r.sm.errorCause());
    }
    {   // unconfigured
        RoofParams p = defParams(); p.driver_type = DriverType::None;
        Rig r(t0, p); r.boot(false, true);
        TEST_ASSERT_EQUAL((int)ErrorCause::Unconfigured, (int)r.sm.errorCause());
    }
    {   // timeout (hbridge: after its own retry), then cause clears when moving again
        Rig r(t0); r.boot(false, true);
        r.startOpening(); r.io.ec = false;
        r.step(200000);
        TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
        TEST_ASSERT_EQUAL((int)ErrorCause::Timeout, (int)r.sm.errorCause());
        r.safe = false;
        r.sm.setOverride(true, r.t);
        TEST_ASSERT_EQUAL((int)DomeCommandResult::Accepted, (int)r.sm.close(r.t));
        r.step(100);
        TEST_ASSERT_EQUAL(ST(Closing), (int)r.sm.status());
        TEST_ASSERT_EQUAL((int)ErrorCause::None, (int)r.sm.errorCause());
    }
    {   // abort
        Rig r(t0); r.boot(false, true);
        r.startOpening(); r.io.ec = false; r.step(500);
        r.sm.abort(); r.step(100);
        TEST_ASSERT_EQUAL((int)ErrorCause::Aborted, (int)r.sm.errorCause());
    }
    {   // driver fault
        Rig r(t0); r.boot(false, true);
        r.startOpening(); r.io.ec = false; r.step(500);
        r.d.flt = DriverFault::Overcurrent; r.step(100);
        TEST_ASSERT_EQUAL((int)ErrorCause::DriverFault, (int)r.sm.errorCause());
    }
    {   // plausibility: opposite endstop while closed
        Rig r(t0); r.boot(false, true);
        r.io.ec = false; r.io.eo = true; r.step(200);
        TEST_ASSERT_EQUAL(ST(Error), (int)r.sm.status());
        TEST_ASSERT_EQUAL((int)ErrorCause::Plausibility, (int)r.sm.errorCause());
    }
    {   // STOP button
        RoofParams p = defParams(); p.button_stop_enabled = true;
        Rig r(t0, p); r.boot(false, true);
        r.io.bs = true; r.step(200);
        TEST_ASSERT_EQUAL((int)ErrorCause::StopPressed, (int)r.sm.errorCause());
    }
}

TEST(alarm_beacon_blinks_when_idle) {
    Rig r(t0); r.boot(false, true);
    r.step(100);
    TEST_ASSERT_FALSE(r.io.beacon);
    r.sm.setAlarmBeacon(true);
    bool sawOn = false, sawOff = false;
    for (int i = 0; i < 300; i++) { r.step(10); (r.io.beacon ? sawOn : sawOff) = true; }
    TEST_ASSERT_TRUE(sawOn);
    TEST_ASSERT_TRUE(sawOff);
    r.sm.setAlarmBeacon(false);
    r.step(20);
    TEST_ASSERT_FALSE(r.io.beacon);
}

static void test_status_and_result_names()
{
    TEST_ASSERT_EQUAL_STRING("Open", shutterStatusName(ShutterStatus::Open));
    TEST_ASSERT_EQUAL_STRING("Closing", shutterStatusName(ShutterStatus::Closing));
    TEST_ASSERT_EQUAL_STRING("Error", shutterStatusName(ShutterStatus::Error));
    TEST_ASSERT_EQUAL_STRING("Unknown", shutterStatusName((ShutterStatus)9));
    TEST_ASSERT_EQUAL_STRING("accepted", domeCommandResultName(DomeCommandResult::Accepted));
    TEST_ASSERT_NULL(domeCommandResultMessage(DomeCommandResult::NoOp));
    TEST_ASSERT_NOT_NULL(domeCommandResultMessage(DomeCommandResult::Busy));
}

int main(int, char**)
{
    UNITY_BEGIN();
    RUN_TEST(test_status_and_result_names);
    RUN2(boot_neither_is_error);
    RUN2(boot_closed);
    RUN2(open_blocked_when_unsafe);
    RUN2(override_allows_open_and_expires);
    RUN2(prewarn_delays_drive_and_beacon_on);
    RUN2(normal_open);
    RUN2(travel_too_fast_is_error);
    RUN2(start_endstop_not_released);
    RUN2(opposite_endstop_while_idle);
    RUN2(both_endstops_error_and_refuse);
    RUN2(timeout_retry_then_error_hbridge);
    RUN2(timeout_no_retry_gate);
    RUN2(reverse_during_retry_pause_respects_deadtime);
    RUN2(driver_fault_error_no_retry);
    RUN2(stop_button);
    RUN2(abort_not_supported_for_gate);
    RUN2(abort_stoppable);
    RUN2(driver_none_not_configured);
    RUN2(clear_error_rederives);
    RUN2(local_open_button_rising_edge);
    RUN2(local_open_button_blocked_by_safety);
    RUN2(button_held_at_boot_does_not_move);
    RUN2(gate_reverse_midtravel_no_deadtime);
    RUN2(error_causes);
    RUN2(alarm_beacon_blinks_when_idle);
    return UNITY_END();
}
