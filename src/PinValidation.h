#pragma once
#include <Arduino.h>
#include "SettingsManager.h"

// Pin capability checks (ESP32 DevKit). -1 = disabled is always acceptable.
bool pinAllowedOutput(int pin);
bool pinAllowedInput(int pin);
bool pinAllowedAdc1(int pin);    // input-only ADC1 pins usable for current sense

// Validates roof pins (only those used by the selected driver type), duplicates among all
// configured roof pins + I2C SDA/SCL + WiFi LED, timing bounds and duty range.
// On failure writes a short message into err and returns false.
bool validateDomeConfig(const DomeConfig& dm, const HardwareConfig& hw, char* err, size_t errSize);
