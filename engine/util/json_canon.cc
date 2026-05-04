#include "util/json_canon.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace aw::util {
namespace {

void ValidateNumbers(const nlohmann::json& value) {
  if (value.is_number_float()) {
    const double v = value.get<double>();
    if (!std::isfinite(v)) {
      throw std::invalid_argument("non-finite number in JSON");
    }
    return;
  }
  if (value.is_array()) {
    for (const auto& item : value) {
      ValidateNumbers(item);
    }
    return;
  }
  if (value.is_object()) {
    for (const auto& item : value.items()) {
      ValidateNumbers(item.value());
    }
    return;
  }
}

}  // namespace

nlohmann::json CanonicalizeJson(const nlohmann::json& input) {
  if (input.is_object()) {
    nlohmann::json out = nlohmann::json::object();
    std::vector<std::string> keys;
    keys.reserve(input.size());
    for (const auto& item : input.items()) {
      keys.push_back(item.key());
    }
    std::sort(keys.begin(), keys.end());
    for (const auto& key : keys) {
      out[key] = CanonicalizeJson(input.at(key));
    }
    return out;
  }
  if (input.is_array()) {
    nlohmann::json out = nlohmann::json::array();
    auto& arr = out.get_ref<nlohmann::json::array_t&>();
    arr.reserve(input.size());
    for (const auto& item : input) {
      out.push_back(CanonicalizeJson(item));
    }
    return out;
  }
  return input;
}

std::string DumpCanonical(const nlohmann::json& input) {
  ValidateNumbers(input);
  const auto canon = CanonicalizeJson(input);
  return canon.dump();
}

nlohmann::json ParseJsonStrict(std::string_view input) {
  auto parsed = nlohmann::json::parse(input.begin(), input.end());
  ValidateNumbers(parsed);
  return parsed;
}

}  // namespace aw::util
