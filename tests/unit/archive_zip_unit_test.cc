/// Unit tests for the zip archive helper.
/// Validates that extraction is confined to the output directory and rejects
/// hostile entry names (zip-slip, rooted, and drive-relative paths).

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <archive.h>
#include <archive_entry.h>

#include "util/archive_zip.h"
#include "util/fs.h"

namespace
{

  namespace fs = std::filesystem;

  fs::path MakeTestRoot()
  {
    using namespace std::chrono;
    const auto stamp =
        duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
    auto root = fs::temp_directory_path() /
                ("integritellent_archive_zip_test_" + std::to_string(stamp));
    fs::create_directories(root);
    return root;
  }

  /// Writes a zip at `zip_path` whose entries are (name, content) pairs.
  /// Uses libarchive directly so entry names can be hostile — the production
  /// writer refuses to emit them.
  bool WriteZipWithEntries(
      const fs::path &zip_path,
      const std::vector<std::pair<std::string, std::string>> &entries)
  {
    archive *writer = archive_write_new();
    archive_write_set_format_zip(writer);
    const auto zip_utf8 = aw::util::PathToUtf8(zip_path);
    if (archive_write_open_filename(writer, zip_utf8.c_str()) != ARCHIVE_OK)
    {
      archive_write_free(writer);
      return false;
    }

    bool ok = true;
    for (const auto &[name, content] : entries)
    {
      archive_entry *entry = archive_entry_new();
      archive_entry_set_pathname(entry, name.c_str());
      archive_entry_set_size(entry, static_cast<la_int64_t>(content.size()));
      archive_entry_set_filetype(entry, AE_IFREG);
      archive_entry_set_perm(entry, 0644);
      if (archive_write_header(writer, entry) != ARCHIVE_OK)
      {
        ok = false;
      }
      else if (!content.empty() &&
               archive_write_data(writer, content.data(), content.size()) < 0)
      {
        ok = false;
      }
      archive_entry_free(entry);
      if (!ok)
      {
        break;
      }
    }

    archive_write_close(writer);
    archive_write_free(writer);
    return ok;
  }

  bool ExpectExtractRejected(const std::string &hostile_name,
                             const char *test_name)
  {
    const auto root = MakeTestRoot();
    const auto zip_path = root / "evil.zip";
    const auto out_dir = root / "out";
    fs::create_directories(out_dir);

    // A safe entry first proves the loop stops at the hostile one rather than
    // failing to open the archive at all.
    if (!WriteZipWithEntries(zip_path, {{"safe.txt", "safe"},
                                        {hostile_name, "owned"}}))
    {
      std::fprintf(stderr, "FAIL %s: could not build test zip\n", test_name);
      fs::remove_all(root);
      return false;
    }

    std::string error;
    const bool extracted = aw::util::ExtractZipArchive(zip_path, out_dir, &error);
    bool ok = true;
    if (extracted)
    {
      std::fprintf(stderr, "FAIL %s: extraction of '%s' should have failed\n",
                   test_name, hostile_name.c_str());
      ok = false;
    }
    if (ok && error.empty())
    {
      std::fprintf(stderr, "FAIL %s: no error message reported\n", test_name);
      ok = false;
    }

    // Nothing may exist outside out_dir (besides the zip we authored).
    for (const auto &item : fs::recursive_directory_iterator(root))
    {
      if (item.path() == zip_path || item.path() == out_dir)
      {
        continue;
      }
      if (!aw::util::IsPathWithinRoot(item.path(), out_dir))
      {
        std::fprintf(stderr, "FAIL %s: file escaped out_dir: %s\n",
                     test_name, item.path().string().c_str());
        ok = false;
      }
    }
    // The classic zip-slip target is a sibling of out_dir.
    if (fs::exists(root / "escape.txt"))
    {
      std::fprintf(stderr, "FAIL %s: ../escape.txt was materialized\n", test_name);
      ok = false;
    }

    fs::remove_all(root);
    return ok;
  }

  bool TestRejectsParentTraversalEntry()
  {
    return ExpectExtractRejected("../escape.txt", "RejectsParentTraversalEntry");
  }

#if defined(_WIN32)
  // Drive-letter names only parse as root-name/absolute paths on Windows; on
  // POSIX "C:evil.dll" is an ordinary (safe) file name.
  bool TestRejectsDriveRelativeEntry()
  {
    return ExpectExtractRejected("C:evil.dll", "RejectsDriveRelativeEntry");
  }

  bool TestRejectsAbsoluteEntry()
  {
    return ExpectExtractRejected("C:/absolute.txt", "RejectsAbsoluteEntry");
  }
#endif

  bool TestRejectsRootedEntry()
  {
    return ExpectExtractRejected("/rooted.txt", "RejectsRootedEntry");
  }

  bool TestExtractsSafeArchive()
  {
    const auto root = MakeTestRoot();
    const auto zip_path = root / "good.zip";
    const auto out_dir = root / "out";
    fs::create_directories(out_dir);

    bool ok = true;
    if (!WriteZipWithEntries(zip_path, {{"a.txt", "alpha"},
                                        {"nested/dir/b.txt", "beta"}}))
    {
      std::fprintf(stderr, "FAIL ExtractsSafeArchive: could not build test zip\n");
      fs::remove_all(root);
      return false;
    }

    std::string error;
    if (!aw::util::ExtractZipArchive(zip_path, out_dir, &error))
    {
      std::fprintf(stderr, "FAIL ExtractsSafeArchive: extraction failed: %s\n",
                   error.c_str());
      ok = false;
    }

    if (ok)
    {
      std::ifstream in(out_dir / "nested" / "dir" / "b.txt", std::ios::binary);
      std::string content((std::istreambuf_iterator<char>(in)),
                          std::istreambuf_iterator<char>());
      if (content != "beta")
      {
        std::fprintf(stderr,
                     "FAIL ExtractsSafeArchive: wrong content: '%s'\n",
                     content.c_str());
        ok = false;
      }
    }

    fs::remove_all(root);
    return ok;
  }

} // namespace

int main()
{
  struct TestCase
  {
    const char *name;
    bool (*fn)();
  };

  const TestCase tests[] = {
      {"RejectsParentTraversalEntry", TestRejectsParentTraversalEntry},
#if defined(_WIN32)
      {"RejectsDriveRelativeEntry", TestRejectsDriveRelativeEntry},
      {"RejectsAbsoluteEntry", TestRejectsAbsoluteEntry},
#endif
      {"RejectsRootedEntry", TestRejectsRootedEntry},
      {"ExtractsSafeArchive", TestExtractsSafeArchive},
  };

  int passed = 0;
  int failed = 0;

  for (const auto &test : tests)
  {
    std::fprintf(stderr, "  RUN  %s\n", test.name);
    if (test.fn())
    {
      std::fprintf(stderr, "  OK   %s\n", test.name);
      ++passed;
    }
    else
    {
      std::fprintf(stderr, "  FAIL %s\n", test.name);
      ++failed;
    }
  }

  std::fprintf(stderr, "\n%d passed, %d failed, %zu total\n",
               passed, failed, sizeof(tests) / sizeof(tests[0]));

  return failed > 0 ? 1 : 0;
}
