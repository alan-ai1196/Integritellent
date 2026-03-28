#pragma once

#include "include/cef_values.h"
#include "nlohmann/json.hpp"

namespace aw::shells::cef
{

  CefRefPtr<CefValue> JsonToCefValue(const nlohmann::json &value);
  nlohmann::json CefValueToJson(CefRefPtr<CefValue> value);

} // namespace aw::shells::cef
