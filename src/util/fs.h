#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aw::util {

std::filesystem::path Utf8ToPath(std::string_view s);
std::string ToLowerAscii(std::string s);

std::filesystem::path GetExeDir();
std::filesystem::path GetAppDataDir();  // %APPDATA%/Integritellent (fallback: AgenticWorkspace)
void EnsureDir(const std::filesystem::path& dir);

std::optional<std::vector<uint8_t>> ReadFileBytes(const std::filesystem::path& path);

std::optional<std::filesystem::path> TryCanonicalize(const std::filesystem::path& path);
bool IsPathWithinRoot(const std::filesystem::path& path,
                      const std::filesystem::path& root);

}  // namespace aw::util
