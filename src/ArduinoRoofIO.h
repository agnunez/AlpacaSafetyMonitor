#pragma once
#include <Arduino.h>
#include "IRoofIO.h"

struct RoofIOConfig {
    int8_t endstop_open_pin = -1;
    int8_t endstop_close_pin = -1;
    bool   endstop_active_low = true;
    int8_t button_open_pin = -1;     // active LOW (to GND)
    int8_t button_close_pin = -1;    // active LOW (to GND)
    int8_t button_stop_pin = -1;     // wired NC: HIGH = pressed / wire broken
    int8_t beacon_pin = -1;
    bool   beacon_active_high = true;
};

class ArduinoRoofIO : public IRoofIO {
public:
    explicit ArduinoRoofIO(const RoofIOConfig& cfg) : _c(cfg) {}

    void begin();
    bool readEndstopOpen() override  { return _endstop(_c.endstop_open_pin); }
    bool readEndstopClosed() override { return _endstop(_c.endstop_close_pin); }
    bool readButtonOpen() override   { return _c.button_open_pin >= 0 && digitalRead(_c.button_open_pin) == LOW; }
    bool readButtonClose() override  { return _c.button_close_pin >= 0 && digitalRead(_c.button_close_pin) == LOW; }
    bool readButtonStop() override   { return _c.button_stop_pin >= 0 && digitalRead(_c.button_stop_pin) == HIGH; }
    void setBeacon(bool on) override;

private:
    RoofIOConfig _c;
    bool _endstop(int8_t pin) const;
    static void _inputPin(int8_t pin);
};
