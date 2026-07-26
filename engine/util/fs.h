#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aw::util {

/// Converts a std::filesystem::path to a UTF-8 std::string suitable for passing
/// to sqlite3 and CEF APIs that expect narrow strings on Windows.
inline std::string PathToUtf8(const std::filesystem::path &path)
{
  const auto u8 = path.u8string();
  std::string out;
  out.reserve(u8.size());
  for (char8_t c : u8)
  {
    out.push_back(static_cast<char>(c));
  }
  return out;
}

std::filesystem::path Utf8ToPath(std::string_view s);
std::string ToLowerAscii(std::string s);

std::filesystem::path GetAppDataDir();  // %APPDATA%/Integritellent (migrates from AgenticWorkspace)
void EnsureDir(const std::filesystem::path& dir);

std::optional<std::vector<uint8_t>> ReadFileBytes(const std::filesystem::path& path);

std::optional<std::filesystem::path> TryCanonicalize(const std::filesystem::path& path);
bool IsPathWithinRoot(const std::filesystem::path& path,
                      const std::filesystem::path& root);

}  // namespace aw::util
