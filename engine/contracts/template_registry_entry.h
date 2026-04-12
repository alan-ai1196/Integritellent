#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/template_release_manifest.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct TemplateRegistryEntry
  {
    std::string id;
    std::string name;
    std::optional<std::string> description;
    int tab_count = 0;
    int pane_count = 0;
    std::string template_kind = "template_release_projection";
    TemplatePromotionState template_promotion_state = TemplatePromotionState::kCandidate;
    std::optional<std::string> source_asset_ref;
    std::optional<std::string> source_revision_ref;
    std::optional<std::string> source_workspace_ref;
    std::vector<std::string> narrative_refs;
    TemplateReleaseIncludes included;
    std::string zip_path;
    std::string folder_path;
    std::optional<std::string> readme_path;
    std::optional<std::string> share_card_path;
    std::string source;
  };

  bool ValidateTemplateRegistryEntry(const TemplateRegistryEntry &entry, std::string *error);
  bool ParseTemplateRegistryEntry(const nlohmann::json &input,
                                  TemplateRegistryEntry *out,
                                  std::string *error);
  nlohmann::json TemplateRegistryEntryToJson(const TemplateRegistryEntry &entry);

} // namespace aw::engine::contracts
