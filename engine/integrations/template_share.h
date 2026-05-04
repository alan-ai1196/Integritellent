#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "contracts/asset_manifest.h"
#include "contracts/template_release_manifest.h"
#include "contracts/template_registry_entry.h"
#include "nlohmann/json.hpp"

namespace aw::integrations {

struct TemplateExportParams {
  std::string workspace_id;
  std::optional<std::filesystem::path> workspace_db_path;
  std::optional<std::filesystem::path> appdata_dir;
  std::filesystem::path out_dir;
  bool target_user_template_library = false;
  std::string name;
  std::string description;
  std::optional<std::string> source_asset_ref;
  std::optional<std::string> source_revision_ref;
  std::optional<std::string> source_workspace_ref;
  aw::engine::contracts::TemplatePromotionState template_promotion_state =
      aw::engine::contracts::TemplatePromotionState::kCandidate;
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
  std::string template_kind;
  std::optional<std::string> template_promotion_state;
  std::optional<std::string> source_asset_ref;
  std::optional<std::string> source_revision_ref;
  std::optional<std::string> source_workspace_ref;
  std::vector<std::string> narrative_refs;
  std::optional<std::string> readme_ref;
  std::optional<std::string> share_card_ref;
  std::string error;
};

TemplateExportResult ExportTemplateSafe(const TemplateExportParams& params);

bool ReadTemplateReleaseManifestFile(const std::filesystem::path &manifest_path,
                                     engine::contracts::TemplateReleaseManifest *out,
                                     std::string *error);
engine::contracts::TemplateRegistryEntry BuildTemplateRegistryEntry(
    const std::string &template_id,
    const engine::contracts::TemplateReleaseManifest &manifest,
    const std::filesystem::path &zip_path,
    const std::string &source);
nlohmann::json BuildTemplateRegistryEntryJson(
    const std::string &template_id,
    const engine::contracts::TemplateReleaseManifest &manifest,
    const std::filesystem::path &zip_path,
    const std::string &source);
std::vector<nlohmann::json> CollectTemplateRegistryEntries(const std::filesystem::path &root,
                                                           const std::string &source);

struct TemplateImportParams {
  std::filesystem::path zip_path;
  std::optional<std::filesystem::path> workspace_db_path;
  std::filesystem::path appdata_dir;
  std::vector<std::string> selected_content_types;
  std::string workspace_conflict_policy = "copy";  // copy | overwrite
  std::string env_conflict_policy = "copy";        // v1: copy only
};

struct TemplateImportResult {
  bool ok = false;
  std::string workspace_id;
  std::filesystem::path workspace_root;
  std::vector<std::string> imported_content_types;
  std::optional<std::string> source_asset_ref;
  std::optional<std::string> source_revision_ref;
  std::optional<std::string> source_workspace_ref;
  std::optional<std::string> template_promotion_state;
  std::vector<std::string> narrative_refs;
  std::optional<std::string> readme_ref;
  std::optional<std::string> share_card_ref;
  std::optional<std::string> readme_path;
  std::optional<std::string> share_card_path;
  std::string error;
};

TemplateImportResult ImportTemplateSafe(const TemplateImportParams& params);

}  // namespace aw::integrations
