#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace aw::util {

uint64_t Fnv1a64(std::string_view s);
std::string Hex64(uint64_t v);
std::string StableHashHex(std::string_view s);
std::string Sha256Hex(std::string_view s);

}  // namespace aw::util
