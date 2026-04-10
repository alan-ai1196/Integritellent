#pragma once

#include <filesystem>
#include <string>

#include "nlohmann/json.hpp"

namespace aw::runner::shared
{

struct ShareManifestIncludes
{
  bool urls = false;
  bool scroll = false;
  bool screenshot = false;
  bool mhtml = false;
};

bool ShareFindUrlWithQueryHash(const std::string &input, std::string *out_url);
bool ShareScanJsonTextForUrlViolation(const std::string &text,
                                      std::string *out_url,
                                      std::string *error);

bool ShareReadFileToString(const std::filesystem::path &path,
                           std::string *out,
                           std::string *error);
bool ShareWriteTextFile(const std::filesystem::path &path,
                        const std::string &data,
                        std::string *error);

bool ShareZipContainsEntry(const std::filesystem::path &zip_path,
                           const std::string &entry_name,
                           std::string *error);
bool ShareZipHasPrefix(const std::filesystem::path &zip_path,
                       const std::string &prefix,
                       bool *has_prefix,
                       std::string *error);

bool ShareValidateManifest(const nlohmann::json &manifest,
                           const ShareManifestIncludes &expected,
                           std::string *error);
bool ShareValidateTemplateTables(const std::filesystem::path &db_path,
                                 std::string *error);
bool ShareValidateTemplateBlockTypes(const std::filesystem::path &db_path,
                                     std::string *error);
bool ShareScanDbForUrlViolations(const std::filesystem::path &db_path,
                                 std::string *error);

} // namespace aw::runner::shared
