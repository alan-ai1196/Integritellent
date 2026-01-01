#include "util/hash.h"

#include <array>

namespace aw::util {

uint64_t Fnv1a64(std::string_view s) {
  constexpr uint64_t kOffset = 1469598103934665603ULL;
  constexpr uint64_t kPrime = 1099511628211ULL;
  uint64_t hash = kOffset;
  for (const unsigned char c : s) {
    hash ^= static_cast<uint64_t>(c);
    hash *= kPrime;
  }
  return hash;
}

std::string Hex64(uint64_t v) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::array<char, 16> out{};
  for (int i = 15; i >= 0; --i) {
    out[static_cast<size_t>(i)] = kHex[v & 0xF];
    v >>= 4;
  }
  return std::string(out.data(), out.size());
}

std::string StableHashHex(std::string_view s) {
  return Hex64(Fnv1a64(s));
}

}  // namespace aw::util

