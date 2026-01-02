#include "util/hash.h"

#include <array>
#include <string>
#include <vector>

#include <windows.h>
#include <bcrypt.h>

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
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  DWORD hash_len = 0;
  DWORD obj_len = 0;
  DWORD data_len = 0;
  NTSTATUS status = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
  if (status != 0) {
    return std::string();
  }

  status = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH,
                             reinterpret_cast<PUCHAR>(&obj_len),
                             sizeof(obj_len), &data_len, 0);
  if (status != 0) {
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }
  status = BCryptGetProperty(alg, BCRYPT_HASH_LENGTH,
                             reinterpret_cast<PUCHAR>(&hash_len),
                             sizeof(hash_len), &data_len, 0);
  if (status != 0) {
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }

  std::vector<uint8_t> hash_object(obj_len);
  status = BCryptCreateHash(alg, &hash, hash_object.data(),
                            static_cast<ULONG>(hash_object.size()),
                            nullptr, 0, 0);
  if (status != 0) {
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }

  status = BCryptHashData(hash,
                          reinterpret_cast<PUCHAR>(const_cast<char*>(s.data())),
                          static_cast<ULONG>(s.size()), 0);
  if (status != 0) {
    BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return std::string();
  }

  std::vector<uint8_t> hash_bytes(hash_len);
  status = BCryptFinishHash(hash, hash_bytes.data(),
                            static_cast<ULONG>(hash_bytes.size()), 0);
  BCryptDestroyHash(hash);
  BCryptCloseAlgorithmProvider(alg, 0);
  if (status != 0) {
    return std::string();
  }

  return BytesToHex(hash_bytes.data(), hash_bytes.size());
}

}  // namespace aw::util
