#include "util/json.h"

#include <stdexcept>

namespace aw::util
{

  nlohmann::json ParseJsonOrThrow(std::string_view text)
  {
    return nlohmann::json::parse(text.begin(), text.end());
  }

  nlohmann::json ParseJsonOrThrow(std::string_view text, size_t max_bytes)
  {
    if (text.size() > max_bytes)
    {
      throw std::invalid_argument("JSON payload exceeds size limit");
    }
    return nlohmann::json::parse(text.begin(), text.end());
  }

} // namespace aw::util
