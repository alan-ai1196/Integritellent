#pragma once

#include <optional>
#include <string>
#include <vector>

#include "contracts/asset_manifest.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  struct TemplateReleaseIncludes
  {
    bool urls = false;
    bool scroll = false;
    bool screenshot = false;
    bool mhtml = false;
  };

  struct TemplateReleaseManifest
  {
    std::string template_version = "0.2";
    std::string template_kind = "template_release_projection";
    std::string name;
    std::optional<std::string> description;
    std::optional<std::string> workspace_name;
    int tab_count = 0;
    int pane_count = 0;
    TemplatePromotionState template_promotion_state = TemplatePromotionState::kCandidate;
    std::optional<std::string> source_workspace_ref;
    std::optional<std::string> source_asset_ref;
    std::optional<std::string> source_revision_ref;
    std::vector<std::string> narrative_refs;
    std::optional<std::string> readme_ref;
    std::optional<std::string> share_card_ref;
    TemplateReleaseIncludes included;
  };

  bool ValidateTemplateReleaseManifest(const TemplateReleaseManifest &manifest, std::string *error);
  bool ParseTemplateReleaseManifest(const nlohmann::json &input,
                                    TemplateReleaseManifest *out,
                                    std::string *error);
  nlohmann::json TemplateReleaseManifestToJson(const TemplateReleaseManifest &manifest);

} // namespace aw::engine::contracts
