#pragma once

#include <string>
#include <string_view>

#include "nlohmann/json.hpp"

namespace aw::util {

nlohmann::json CanonicalizeJson(const nlohmann::json& input);
std::string DumpCanonical(const nlohmann::json& input);
nlohmann::json ParseJsonStrict(std::string_view input);

}  // namespace aw::util
