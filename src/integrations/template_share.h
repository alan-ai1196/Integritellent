#pragma once

#include <filesystem>
#include <string>

#include "nlohmann/json.hpp"

namespace aw::integrations {

struct TemplateExportParams {
  std::filesystem::path workspace_dir;
  std::filesystem::path adapters_dir;
  std::filesystem::path out_dir;
  std::string name;
  std::string description;
};

struct TemplateExportResult {
  bool ok = false;
  std::filesystem::path output_dir;
  std::filesystem::path zip_path;
  std::filesystem::path readme_path;
  std::filesystem::path share_card_path;
  std::string share_card_text;
  std::string entry_page_id;
  nlohmann::json manifest;
  std::string error;
};

TemplateExportResult ExportTemplateSafe(const TemplateExportParams& params);

struct TemplateImportParams {
  std::filesystem::path zip_path;
  std::filesystem::path appdata_dir;
  bool activate = true;
};

struct TemplateImportResult {
  bool ok = false;
  std::filesystem::path workspace_dir;
  std::filesystem::path active_workspace_dir;
  std::string entry_page_id;
  std::string error;
};

TemplateImportResult ImportTemplateSafe(const TemplateImportParams& params);

}  // namespace aw::integrations
