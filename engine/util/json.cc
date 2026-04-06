#include "util/json.h"

namespace aw::util
{

  nlohmann::json ParseJsonOrThrow(std::string_view text)
  {
    return nlohmann::json::parse(text.begin(), text.end());
  }

} // namespace aw::util
