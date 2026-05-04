#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  enum class AssetLifecycleState
  {
    kDraft,
    kStable,
    kPublished,
    kDeprecated,
  };

  enum class TemplatePromotionState
  {
    kNone,
    kCandidate,
    kPublished,
    kDeprecated,
  };

  std::string_view AssetLifecycleStateToString(AssetLifecycleState value);
  bool TryParseAssetLifecycleState(std::string_view raw, AssetLifecycleState *out);

  std::string_view TemplatePromotionStateToString(TemplatePromotionState value);
  bool TryParseTemplatePromotionState(std::string_view raw, TemplatePromotionState *out);

  struct AssetLineage
  {
    std::string asset_id;
    std::string branch_id;
    std::string revision_id;
    std::vector<std::string> parent_revision_ids;
    std::optional<std::string> derived_from_asset_id;
    std::optional<std::string> version_label;
  };

  struct AssetNarrativeRefs
  {
    std::vector<std::string> narrative_refs;
    std::optional<std::string> notes_ref;
    std::optional<std::string> documentation_ref;
  };

  struct AssetManifest
  {
    std::string manifest_version = "1.0";
    std::string asset_id;
    std::string asset_kind = "graph";
    std::string display_name;
    AssetLifecycleState lifecycle_state = AssetLifecycleState::kDraft;
    AssetLineage lineage;
    std::string structure_ref;
    std::optional<std::string> workspace_ref;
    std::optional<std::string> template_ref;
    TemplatePromotionState template_promotion_state = TemplatePromotionState::kNone;
    std::vector<std::string> capability_refs;
    std::vector<std::string> policy_refs;
    std::vector<std::string> run_refs;
    std::vector<std::string> audit_refs;
    std::vector<std::string> tags;
    AssetNarrativeRefs narrative;
    nlohmann::json metadata = nlohmann::json::object();
    DeprecationStatus deprecation_status = DeprecationStatus::kActive;
  };

  bool ValidateAssetLineage(const AssetLineage &lineage, std::string *error);
  bool ValidateAssetNarrativeRefs(const AssetNarrativeRefs &refs, std::string *error);
  bool ValidateAssetManifest(const AssetManifest &manifest, std::string *error);

  bool ParseAssetLineage(const nlohmann::json &input,
                         AssetLineage *out,
                         std::string *error);
  bool ParseAssetNarrativeRefs(const nlohmann::json &input,
                               AssetNarrativeRefs *out,
                               std::string *error);
  bool ParseAssetManifest(const nlohmann::json &input,
                          AssetManifest *out,
                          std::string *error);

  nlohmann::json AssetLineageToJson(const AssetLineage &lineage);
  nlohmann::json AssetNarrativeRefsToJson(const AssetNarrativeRefs &refs);
  nlohmann::json AssetManifestToJson(const AssetManifest &manifest);

} // namespace aw::engine::contracts
