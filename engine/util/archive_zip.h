#pragma once

#include <filesystem>
#include <string>

namespace aw::util
{

bool CreateZipArchiveFromDirectory(const std::filesystem::path &source_dir,
                                   const std::filesystem::path &zip_path,
                                   std::string *error);

bool ExtractZipArchive(const std::filesystem::path &zip_path,
                       const std::filesystem::path &out_dir,
                       std::string *error);

bool ZipArchiveContainsEntry(const std::filesystem::path &zip_path,
                             const std::string &entry_name,
                             bool *contains,
                             std::string *error);

bool ZipArchiveHasPrefix(const std::filesystem::path &zip_path,
                         const std::string &prefix,
                         bool *has_prefix,
                         std::string *error);

} // namespace aw::util
