#include "util/archive_zip.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <archive.h>
#include <archive_entry.h>

#include "util/fs.h"

namespace aw::util
{
  namespace
  {
    FILE *OpenFileRead(const std::filesystem::path &path)
    {
    #if defined(_WIN32)
      return _wfopen(path.c_str(), L"rb");
    #else
      return fopen(path.c_str(), "rb");
    #endif
    }

    FILE *OpenFileWrite(const std::filesystem::path &path)
    {
    #if defined(_WIN32)
      return _wfopen(path.c_str(), L"wb");
    #else
      return fopen(path.c_str(), "wb");
    #endif
    }

    bool IsSafeArchiveEntry(const std::filesystem::path &rel_path)
    {
      // Reject rooted and drive-relative names as well as absolute ones: on
      // Windows path("C:evil.dll").is_absolute() is false and path("/evil.dll")
      // has no root name, yet `out_dir / rel` discards or truncates out_dir for
      // both.
      if (rel_path.empty() || rel_path.is_absolute() ||
          rel_path.has_root_name() || rel_path.has_root_directory())
      {
        return false;
      }
      for (const auto &part : rel_path)
      {
        if (part == "..")
        {
          return false;
        }
      }
      return true;
    }

    std::string ArchiveError(archive *a, const char *fallback)
    {
      // archive_error_string() can return NULL (OOM, read-filter init, zlib
      // Z_STREAM_ERROR); assigning NULL to std::string is undefined behaviour.
      const char *message = a ? archive_error_string(a) : nullptr;
      return message ? message : fallback;
    }

    std::string PathToArchiveString(const std::filesystem::path &path)
    {
      const auto generic = path.generic_u8string();
      if (generic.empty())
      {
        return std::string();
      }
      std::string out;
      out.reserve(generic.size());
      for (char8_t ch : generic)
      {
        out.push_back(static_cast<char>(ch));
      }
      return out;
    }

  } // namespace

  bool ExtractZipArchive(const std::filesystem::path &zip_path,
                         const std::filesystem::path &out_dir,
                         std::string *error)
  {
    FILE *file = OpenFileRead(zip_path);
    if (!file)
    {
      if (error)
      {
        *error = "failed to open zip file";
      }
      return false;
    }

    archive *reader = archive_read_new();
    archive_read_support_filter_all(reader);
    archive_read_support_format_zip(reader);
    if (archive_read_open_FILE(reader, file) != ARCHIVE_OK)
    {
      if (error)
      {
        *error = ArchiveError(reader, "failed to open zip archive");
      }
      archive_read_free(reader);
      fclose(file);
      return false;
    }

    bool ok = true;
    archive_entry *entry = nullptr;
    int header_status = ARCHIVE_OK;
    while ((header_status = archive_read_next_header(reader, &entry)) == ARCHIVE_OK)
    {
      const char *name = archive_entry_pathname(entry);
      if (!name || *name == '\0')
      {
        archive_read_data_skip(reader);
        continue;
      }

      const auto rel = Utf8ToPath(name);
      if (!IsSafeArchiveEntry(rel))
      {
        if (error)
        {
          *error = "zip entry path is unsafe";
        }
        ok = false;
        break;
      }

      const auto target = out_dir / rel;
      if (!IsPathWithinRoot(target, out_dir))
      {
        if (error)
        {
          *error = "zip entry path is unsafe";
        }
        ok = false;
        break;
      }
      const auto type = archive_entry_filetype(entry);
      if (type == AE_IFDIR)
      {
        try
        {
          EnsureDir(target);
        }
        catch (const std::exception &e)
        {
          if (error)
          {
            *error = e.what();
          }
          ok = false;
          break;
        }
        continue;
      }

      try
      {
        EnsureDir(target.parent_path());
      }
      catch (const std::exception &e)
      {
        if (error)
        {
          *error = e.what();
        }
        ok = false;
        break;
      }

      std::ofstream out(target, std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
        {
          *error = "failed to write: " + target.string();
        }
        ok = false;
        break;
      }

      char buffer[8192];
      la_ssize_t bytes = 0;
      while ((bytes = archive_read_data(reader, buffer, sizeof(buffer))) > 0)
      {
        out.write(buffer, static_cast<std::streamsize>(bytes));
        if (!out.good())
        {
          if (error)
          {
            *error = "failed to write: " + target.string();
          }
          ok = false;
          break;
        }
      }
      if (!ok)
      {
        break;
      }
      if (bytes < 0)
      {
        if (error)
        {
          *error = ArchiveError(reader, "failed to read zip entry data");
        }
        ok = false;
        break;
      }
    }

    if (ok && header_status != ARCHIVE_EOF)
    {
      if (error)
      {
        *error = ArchiveError(reader, "failed to read zip entry header");
      }
      ok = false;
    }

    archive_read_free(reader);
    fclose(file);
    return ok;
  }

  bool ZipArchiveContainsEntry(const std::filesystem::path &zip_path,
                               const std::string &entry_name,
                               bool *contains,
                               std::string *error)
  {
    if (contains)
    {
      *contains = false;
    }

    FILE *file = OpenFileRead(zip_path);
    if (!file)
    {
      if (error)
      {
        *error = "failed to open zip file";
      }
      return false;
    }

    archive *reader = archive_read_new();
    archive_read_support_filter_all(reader);
    archive_read_support_format_zip(reader);
    if (archive_read_open_FILE(reader, file) != ARCHIVE_OK)
    {
      if (error)
      {
        *error = ArchiveError(reader, "failed to open zip archive");
      }
      archive_read_free(reader);
      fclose(file);
      return false;
    }

    archive_entry *entry = nullptr;
    while (archive_read_next_header(reader, &entry) == ARCHIVE_OK)
    {
      const char *name = archive_entry_pathname(entry);
      if (name && entry_name == name)
      {
        if (contains)
        {
          *contains = true;
        }
        break;
      }
      archive_read_data_skip(reader);
    }

    archive_read_free(reader);
    fclose(file);
    return true;
  }

  bool ZipArchiveHasPrefix(const std::filesystem::path &zip_path,
                           const std::string &prefix,
                           bool *has_prefix,
                           std::string *error)
  {
    if (has_prefix)
    {
      *has_prefix = false;
    }

    FILE *file = OpenFileRead(zip_path);
    if (!file)
    {
      if (error)
      {
        *error = "failed to open zip file";
      }
      return false;
    }

    archive *reader = archive_read_new();
    archive_read_support_filter_all(reader);
    archive_read_support_format_zip(reader);
    if (archive_read_open_FILE(reader, file) != ARCHIVE_OK)
    {
      if (error)
      {
        *error = ArchiveError(reader, "failed to open zip archive");
      }
      archive_read_free(reader);
      fclose(file);
      return false;
    }

    archive_entry *entry = nullptr;
    while (archive_read_next_header(reader, &entry) == ARCHIVE_OK)
    {
      const char *name = archive_entry_pathname(entry);
      if (name && prefix == std::string(name).substr(0, prefix.size()))
      {
        if (has_prefix)
        {
          *has_prefix = true;
        }
        break;
      }
      archive_read_data_skip(reader);
    }

    archive_read_free(reader);
    fclose(file);
    return true;
  }

  bool CreateZipArchiveFromDirectory(const std::filesystem::path &source_dir,
                                     const std::filesystem::path &zip_path,
                                     std::string *error)
  {
    std::error_code ec;
    std::filesystem::remove(zip_path, ec);
    FILE *file = OpenFileWrite(zip_path);
    if (!file)
    {
      if (error)
      {
        *error = "failed to open zip output: " + zip_path.string();
      }
      return false;
    }

    archive *writer = archive_write_new();
    archive_write_set_format_zip(writer);
    if (archive_write_open_FILE(writer, file) != ARCHIVE_OK)
    {
      if (error)
      {
        *error = "archive_write_open_FILE failed: " +
                 ArchiveError(writer, "unknown archive error");
      }
      archive_write_free(writer);
      fclose(file);
      return false;
    }

    bool ok = true;
    for (auto it = std::filesystem::recursive_directory_iterator(source_dir, ec);
         it != std::filesystem::recursive_directory_iterator();
         it.increment(ec))
    {
      if (ec)
      {
        if (error)
        {
          *error = ec.message();
        }
        ok = false;
        break;
      }

      const auto &entry = *it;
      if (!entry.is_regular_file(ec))
      {
        continue;
      }

      const auto rel = entry.path().lexically_relative(source_dir);
      if (!IsSafeArchiveEntry(rel))
      {
        if (error)
        {
          *error = "zip entry path is unsafe";
        }
        ok = false;
        break;
      }

      auto *archive_entry_ptr = archive_entry_new();
      const auto rel_string = PathToArchiveString(rel);
      archive_entry_set_pathname(archive_entry_ptr, rel_string.c_str());
      archive_entry_set_size(archive_entry_ptr, static_cast<la_int64_t>(entry.file_size(ec)));
      archive_entry_set_filetype(archive_entry_ptr, AE_IFREG);
      archive_entry_set_perm(archive_entry_ptr, 0644);

      if (archive_write_header(writer, archive_entry_ptr) != ARCHIVE_OK)
      {
        if (error)
        {
          *error = "archive_write_header failed for " + rel_string + ": " +
                   ArchiveError(writer, "unknown archive error");
        }
        archive_entry_free(archive_entry_ptr);
        ok = false;
        break;
      }

      std::ifstream in(entry.path(), std::ios::binary);
      if (!in.is_open())
      {
        if (error)
        {
          *error = "failed to read: " + entry.path().string();
        }
        archive_entry_free(archive_entry_ptr);
        ok = false;
        break;
      }

      std::vector<char> buffer(8192);
      while (in.good())
      {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto read_bytes = in.gcount();
        if (read_bytes <= 0)
        {
          break;
        }
        if (archive_write_data(writer, buffer.data(), static_cast<size_t>(read_bytes)) < 0)
        {
          if (error)
          {
            *error = "archive_write_data failed for " + rel_string + ": " +
                     ArchiveError(writer, "unknown archive error");
          }
          ok = false;
          break;
        }
      }

      archive_entry_free(archive_entry_ptr);
      if (!ok)
      {
        break;
      }
    }

    archive_write_close(writer);
    archive_write_free(writer);
    fclose(file);
    if (!ok)
    {
      std::filesystem::remove(zip_path, ec);
    }
    return ok;
  }

} // namespace aw::util
