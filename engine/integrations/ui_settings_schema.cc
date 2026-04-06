#include "integrations/ui_settings_schema.h"

#include <algorithm>
#include <cctype>

namespace aw::integrations {
namespace {

std::string ToLowerAscii(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return value;
}

}  // namespace

std::string NormalizeLocale(const std::string& value) {
  const auto lower = ToLowerAscii(value);
  if (lower == "en-us" || lower == "en_us" || lower == "en") {
    return kDefaultLocale;
  }
  return kDefaultLocale;
}

nlohmann::json SupportedLocalesJson() {
  return nlohmann::json::array({kDefaultLocale});
}

bool NormalizeUiSettings(nlohmann::json* settings,
                         bool* changed,
                         std::string* error) {
  if (!settings) {
    if (error) {
      *error = "settings is null";
    }
    return false;
  }
  bool local_changed = false;
  if (!settings->is_object()) {
    *settings = nlohmann::json::object();
    local_changed = true;
  }

  int current_version = 0;
  if (settings->contains("settings_schema_version") &&
      settings->at("settings_schema_version").is_number_integer()) {
    current_version = settings->at("settings_schema_version").get<int>();
  }

  // Legacy migration path: old "language" field -> locale.
  if (!settings->contains("locale") &&
      settings->contains("language") &&
      settings->at("language").is_string()) {
    (*settings)["locale"] = NormalizeLocale(settings->at("language").get<std::string>());
    local_changed = true;
  }

  if (!settings->contains("locale") || !settings->at("locale").is_string()) {
    (*settings)["locale"] = kDefaultLocale;
    local_changed = true;
  } else {
    const auto normalized = NormalizeLocale(settings->at("locale").get<std::string>());
    if (settings->at("locale").get<std::string>() != normalized) {
      (*settings)["locale"] = normalized;
      local_changed = true;
    }
  }

  if (current_version != kUiSettingsSchemaVersion) {
    (*settings)["settings_schema_version"] = kUiSettingsSchemaVersion;
    local_changed = true;
  }

  if (changed) {
    *changed = local_changed;
  }
  return true;
}

}  // namespace aw::integrations

