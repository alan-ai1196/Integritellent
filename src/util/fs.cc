#include "util/fs.h"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

#include "util/runtime_paths.h"

namespace aw::util {

std::filesystem::path Utf8ToPath(std::string_view s) {
  std::u8string utf8;
  utf8.reserve(s.size());
  for (char c : s) {
    utf8.push_back(static_cast<char8_t>(c));
  }
  return std::filesystem::path(utf8);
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

std::filesystem::path GetAppDataDir() {
  return std::filesystem::path(GetAppDataRoot());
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
  auto normalize = [](const std::filesystem::path& input) {
    std::error_code ec;
    auto value = std::filesystem::weakly_canonical(input, ec);
    if (ec) {
      ec.clear();
      value = std::filesystem::absolute(input, ec);
      if (ec) {
        value = input;
      }
    }
    value.make_preferred();
    auto text = value.wstring();
    // Normalize Win32 verbatim prefixes so canonicalized and non-canonicalized
    // paths compare consistently on GitHub Actions runners.
    constexpr std::wstring_view verbatim_prefix = L"\\\\?\\";
    constexpr std::wstring_view unc_prefix = L"UNC\\";
    if (text.rfind(verbatim_prefix, 0) == 0) {
      text.erase(0, verbatim_prefix.size());
      if (text.rfind(unc_prefix, 0) == 0) {
        text.erase(0, unc_prefix.size());
        text.insert(0, L"\\\\");
      }
    }
    return text;
  };

  const auto p_str = normalize(path);
  const auto r_str = normalize(root);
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
