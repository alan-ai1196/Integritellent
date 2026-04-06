#pragma once

#include <string>

#include "nlohmann/json.hpp"

namespace aw::integrations {

inline constexpr int kUiSettingsSchemaVersion = 2;
inline constexpr const char* kDefaultLocale = "en-US";

std::string NormalizeLocale(const std::string& value);
nlohmann::json SupportedLocalesJson();

// Normalizes and migrates persisted ui_settings payload in-place.
// Returns false only when arguments are invalid.
bool NormalizeUiSettings(nlohmann::json* settings,
                         bool* changed,
                         std::string* error);

}  // namespace aw::integrations

