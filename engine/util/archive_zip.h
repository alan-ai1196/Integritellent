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

} // namespace aw::util
