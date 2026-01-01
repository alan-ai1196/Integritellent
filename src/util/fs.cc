#include "util/fs.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

namespace aw::util {

std::filesystem::path Utf8ToPath(std::string_view s) {
  // On Windows std::filesystem::path accepts UTF-8 via u8path.
  return std::filesystem::u8path(s.begin(), s.end());
}

std::string ToLowerAscii(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
    if (c >= 'A' && c <= 'Z') {
      return static_cast<char>(c - 'A' + 'a');
    }
    return static_cast<char>(c);
  });
  return s;
}

std::filesystem::path GetExeDir() {
  wchar_t buffer[MAX_PATH] = {};
  const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
  if (len == 0 || len >= MAX_PATH) {
    throw std::runtime_error("GetModuleFileNameW failed");
  }
  return std::filesystem::path(buffer).parent_path();
}

std::filesystem::path GetAppDataDir() {
  const wchar_t* appdata = _wgetenv(L"APPDATA");
  if (!appdata || wcslen(appdata) == 0) {
    return GetExeDir() / "appdata";
  }
  const auto base = std::filesystem::path(appdata);
  const auto new_path = base / "Integritellent";
  const auto legacy_path = base / "AgenticWorkspace";
  std::error_code ec;
  if (std::filesystem::exists(new_path, ec) && !ec) {
    return new_path;
  }
  if (std::filesystem::exists(legacy_path, ec) && !ec) {
    return legacy_path;
  }
  return new_path;
}

void EnsureDir(const std::filesystem::path& dir) {
  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    throw std::runtime_error("create_directories failed: " + ec.message());
  }
}

std::optional<std::vector<uint8_t>> ReadFileBytes(const std::filesystem::path& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) {
    return std::nullopt;
  }

  FILE* fp = nullptr;
  _wfopen_s(&fp, path.c_str(), L"rb");
  if (!fp) {
    return std::nullopt;
  }
  std::vector<uint8_t> data;
  data.resize(static_cast<size_t>(size));
  const auto read = fread(data.data(), 1, data.size(), fp);
  fclose(fp);
  if (read != data.size()) {
    return std::nullopt;
  }
  return data;
}

std::optional<std::filesystem::path> TryCanonicalize(const std::filesystem::path& path) {
  std::error_code ec;
  auto canon = std::filesystem::weakly_canonical(path, ec);
  if (ec) {
    return std::nullopt;
  }
  return canon;
}

bool IsPathWithinRoot(const std::filesystem::path& path,
                      const std::filesystem::path& root) {
  auto p = path;
  auto r = root;
  p.make_preferred();
  r.make_preferred();
  const auto p_str = p.wstring();
  const auto r_str = r.wstring();
  if (p_str.size() < r_str.size()) {
    return false;
  }
  if (_wcsnicmp(p_str.c_str(), r_str.c_str(), r_str.size()) != 0) {
    return false;
  }
  // Ensure boundary: "C:\\root2" should not match "C:\\root".
  if (p_str.size() > r_str.size()) {
    const wchar_t next = p_str[r_str.size()];
    if (next != L'\\' && next != L'/') {
      return false;
    }
  }
  return true;
}

}  // namespace aw::util
