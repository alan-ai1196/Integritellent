#pragma once

#include <string_view>

#include "include/cef_values.h"
#include "nlohmann/json.hpp"

namespace aw::util {

nlohmann::json ParseJsonOrThrow(std::string_view s);

// Minimal conversion helpers used by the DevTools bridge.
CefRefPtr<CefValue> JsonToCefValue(const nlohmann::json& j);
nlohmann::json CefValueToJson(CefRefPtr<CefValue> v);

}  // namespace aw::util

