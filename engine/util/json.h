#pragma once

#include <cstddef>
#include <string_view>

#include "nlohmann/json.hpp"

namespace aw::util
{

  /// Maximum size for JSON payloads parsed from untrusted sources (renderer IPC).
  /// 4 MiB is generous for structured data while preventing trivial memory exhaustion.
  inline constexpr size_t kMaxUntrustedJsonBytes = 4 * 1024 * 1024;

  nlohmann::json ParseJsonOrThrow(std::string_view text);

  /// Parse with a size cap. Throws std::invalid_argument if text exceeds max_bytes.
  nlohmann::json ParseJsonOrThrow(std::string_view text, size_t max_bytes);

} // namespace aw::util
