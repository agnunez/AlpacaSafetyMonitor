#include "ArduinoRoofIO.h"

void ArduinoRoofIO::_inputPin(int8_t pin)
{
    if (pin < 0) return;
    // GPIO34..39 are input-only and have no internal pull-ups (external pull-ups required)
    if (pin >= 34 && pin <= 39) pinMode(pin, INPUT);
    else pinMode(pin, INPUT_PULLUP);
}

void ArduinoRoofIO::begin()
{
    // Beacon first: preload the inactive level, then make it an output
    if (_c.beacon_pin >= 0) {
        digitalWrite(_c.beacon_pin, _c.beacon_active_high ? LOW : HIGH);
        pinMode(_c.beacon_pin, OUTPUT);
        digitalWrite(_c.beacon_pin, _c.beacon_active_high ? LOW : HIGH);
    }
    _inputPin(_c.endstop_open_pin);
    _inputPin(_c.endstop_close_pin);
    _inputPin(_c.button_open_pin);
    _inputPin(_c.button_close_pin);
    _inputPin(_c.button_stop_pin);
}

bool ArduinoRoofIO::_endstop(int8_t pin) const
{
    if (pin < 0) return false;
    int v = digitalRead(pin);
    return _c.endstop_active_low ? (v == LOW) : (v == HIGH);
}

void ArduinoRoofIO::setBeacon(bool on)
{
    if (_c.beacon_pin < 0) return;
    digitalWrite(_c.beacon_pin, (on == _c.beacon_active_high) ? HIGH : LOW);
}
