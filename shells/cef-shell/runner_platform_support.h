#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace aw::runner
{

void InitLogging(const std::filesystem::path &log_path);
std::wstring QuoteArg(const std::wstring &arg);
std::wstring JoinCommandLine(const std::vector<std::wstring> &args);
std::optional<std::filesystem::path> ResolveExecutablePath(const std::filesystem::path &exe);
int CountWindowsByClassName(const wchar_t *class_name);
bool WaitForWindowCount(const wchar_t *class_name,
                        int min_count,
                        int timeout_ms,
                        int *out_count);
bool WaitForLogSubstring(const std::filesystem::path &path,
                         const std::string &needle,
                         int timeout_ms);

} // namespace aw::runner
