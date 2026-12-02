#pragma once
// Central settings validation (pure C++14, no Arduino).
// Every field of every section is checked; all problems are collected as {field, message}
// (field = "section.name", e.g. "safety.sky_temp.weight"). Nothing is applied here.
#include <string>
#include <vector>
#include "SettingsTypes.h"

namespace settingscore {

struct FieldError {
    std::string field;
    std::string message;
};

class ValidationResult {
public:
    void add(const std::string& field, const std::string& message) { _errors.push_back({field, message}); }
    bool ok() const { return _errors.empty(); }
    size_t count() const { return _errors.size(); }
    const std::vector<FieldError>& errors() const { return _errors; }
    // True if any error carries exactly this field name
    bool has(const std::string& field) const {
        for (const FieldError& e : _errors) if (e.field == field) return true;
        return false;
    }
    // "field: message; field: message" (for logs / plain-text errors)
    std::string summary() const {
        std::string s;
        for (const FieldError& e : _errors) { if (!s.empty()) s += "; "; s += e.field + ": " + e.message; }
        return s;
    }
private:
    std::vector<FieldError> _errors;
};

// ESP32 DevKit pin capabilities. -1 = disabled is always acceptable.
bool pinAllowedOutput(int pin);
bool pinAllowedInput(int pin);
bool pinAllowedAdc1(int pin);    // input-only ADC1 pins usable for current sense

// Section validators (each only reports problems of its own section)
void validateHardware(const HardwareConfig& hw, ValidationResult& vr);
void validateSafety(const SafetyConfig& sf, ValidationResult& vr);
void validateMqtt(const MqttConfig& mq, ValidationResult& vr);
// Dome pins used by the selected driver + timing bounds. Duplicate-pin detection across
// sections is done by validatePinConflicts().
void validateDome(const DomeConfig& dm, const HardwareConfig& hw, ValidationResult& vr);
// Cross-section pin conflicts: I2C SDA/SCL, WiFi LED, roof pins, buttons, beacon
void validatePinConflicts(const Settings& s, ValidationResult& vr);

// All of the above
void validateSettings(const Settings& s, ValidationResult& vr);

// API key (secret handled outside Settings): "" clears; otherwise at most 32 printable characters
void validateApiKey(const char* key, ValidationResult& vr);

} // namespace settingscore
