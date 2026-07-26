#include "util/fs.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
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

std::string TrimWhitespace(std::string s) {
  auto is_space = [](unsigned char c) { return std::isspace(c) != 0; };
  size_t start = 0;
  while (start < s.size() && is_space(static_cast<unsigned char>(s[start]))) {
    start++;
  }
  size_t end = s.size();
  while (end > start && is_space(static_cast<unsigned char>(s[end - 1]))) {
    end--;
  }
  return s.substr(start, end - start);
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

  std::ifstream in(path, std::ios::binary);
  if (!in.is_open()) {
    return std::nullopt;
  }
  std::vector<uint8_t> data;
  data.resize(static_cast<size_t>(size));
  in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!in || static_cast<size_t>(in.gcount()) != data.size()) {
    return std::nullopt;
  }
  return data;
}

bool WriteFileAtomic(const std::filesystem::path& path,
                     std::string_view data,
                     std::string* error) {
  auto tmp = path;
  tmp += ".tmp";

  // Removes the temp file on every exit path until the rename succeeds.
  struct TmpRemover {
    const std::filesystem::path& tmp;
    bool armed = true;
    ~TmpRemover() {
      if (armed) {
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
      }
    }
  } remover{tmp};

  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
      if (error) {
        *error = "failed to open temp file";
      }
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out.good()) {
      if (error) {
        *error = "failed to write temp file";
      }
      return false;
    }
    out.close();
    if (out.fail()) {
      if (error) {
        *error = "failed to close temp file";
      }
      return false;
    }
  }

  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);
  if (ec) {
    if (error) {
      *error = "failed to rename temp file: " + ec.message();
    }
    return false;
  }
  remover.armed = false;
  return true;
}

bool WriteFileAtomic(const std::filesystem::path& path,
                     const std::vector<uint8_t>& data,
                     std::string* error) {
  const std::string_view view =
      data.empty()
          ? std::string_view()
          : std::string_view(reinterpret_cast<const char*>(data.data()), data.size());
  return WriteFileAtomic(path, view, error);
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
#if defined(_WIN32)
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
#else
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
    return value.string();
  };

  const auto p_str = normalize(path);
  const auto r_str = normalize(root);
  if (p_str.size() < r_str.size()) {
    return false;
  }
  if (p_str.compare(0, r_str.size(), r_str) != 0) {
    return false;
  }
  if (p_str.size() > r_str.size()) {
    const char next = p_str[r_str.size()];
    if (next != '/' && next != '\\') {
      return false;
    }
  }
  return true;
#endif
}

}  // namespace aw::util
