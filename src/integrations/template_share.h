#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::integrations {

struct TemplateExportParams {
  std::string workspace_id;
  std::filesystem::path out_dir;
  std::string name;
  std::string description;
  bool include_urls = false;
  bool include_scroll = false;
  bool include_screenshot = false;
  bool include_mhtml = false;
};

struct TemplateExportResult {
  bool ok = false;
  std::filesystem::path output_dir;
  std::filesystem::path zip_path;
  std::filesystem::path readme_path;
  std::filesystem::path share_card_path;
  std::string share_card_text;
  nlohmann::json manifest;
  std::string error;
};

TemplateExportResult ExportTemplateSafe(const TemplateExportParams& params);

struct TemplateImportParams {
  std::filesystem::path zip_path;
  std::filesystem::path appdata_dir;
  std::vector<std::string> selected_content_types;
  std::string workspace_conflict_policy = "copy";  // copy | overwrite
  std::string env_conflict_policy = "copy";        // copy | overwrite
};

struct TemplateImportResult {
  bool ok = false;
  std::string workspace_id;
  std::filesystem::path workspace_root;
  std::vector<std::string> imported_content_types;
  std::string error;
};

TemplateImportResult ImportTemplateSafe(const TemplateImportParams& params);

}  // namespace aw::integrations
