#pragma once

#include <string_view>

#include "nlohmann/json.hpp"

namespace aw::util
{

  nlohmann::json ParseJsonOrThrow(std::string_view text);

} // namespace aw::util
