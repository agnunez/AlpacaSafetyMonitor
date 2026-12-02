#pragma once
// Repairs stored settings so that legacy / hand-edited / partially corrupt values cannot make
// every later POST fail validation. Pure C++14.
//
// Each invalid field (as reported by the validator) is replaced by its default; two obvious
// cases are repaired differently:
//   dome.stale_safety_ms below 2x measure interval -> raised to 2x interval (default if larger)
//   mqtt.broker missing while MQTT is enabled      -> MQTT is disabled
// Pin conflicts are resolved by resetting the later pin to its default; whatever is still
// invalid after a few passes is repaired by resetting the whole section (secrets and dome
// identity are never touched).
#include <string>
#include <vector>
#include "SettingsTypes.h"

namespace settingscore {

// Returns the number of repaired fields; `changed` receives their names ("section.field"),
// without duplicates.
size_t sanitizeSettings(Settings& s, std::vector<std::string>& changed);

} // namespace settingscore
