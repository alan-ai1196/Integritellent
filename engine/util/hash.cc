#include "util/hash.h"

#include <array>
#include <string>

#include <sodium.h>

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

bool EnsureSodiumReady() {
  static const bool ready = []() {
    return sodium_init() >= 0;
  }();
  return ready;
}

namespace {

std::string BytesToHex(const uint8_t* data, size_t len) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string out;
  out.resize(len * 2);
  for (size_t i = 0; i < len; i++) {
    out[i * 2] = kHex[(data[i] >> 4) & 0xF];
    out[i * 2 + 1] = kHex[data[i] & 0xF];
  }
  return out;
}

}  // namespace

std::string Sha256Hex(std::string_view s) {
  if (!EnsureSodiumReady()) {
    return std::string();
  }

  std::array<unsigned char, crypto_hash_sha256_BYTES> hash_bytes{};
  const int status = crypto_hash_sha256(
      hash_bytes.data(),
      reinterpret_cast<const unsigned char*>(s.data()),
      static_cast<unsigned long long>(s.size()));
  if (status != 0) {
    return std::string();
  }
  return BytesToHex(hash_bytes.data(), hash_bytes.size());
}

}  // namespace aw::util
