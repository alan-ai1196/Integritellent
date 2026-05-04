#include "contracts/asset_manifest.h"

#include "contracts/parse_semantics.h"

#include <string_view>

namespace aw::engine::contracts
{
  namespace
  {

    bool ParseRequiredStringField(const nlohmann::json &input,
                                  std::string_view key,
                                  std::string *out,
                                  std::string *error)
    {
      std::string value;
      const auto state = ReadContractStringField(input, key, &value);
      if (state != ContractStringFieldState::kValid)
      {
        SetContractParseError(error, key, state, "non-empty string");
        return false;
      }
      if (out)
      {
        *out = std::move(value);
      }
      return true;
    }

    bool ParseOptionalStringField(const nlohmann::json &input,
                                  std::string_view key,
                                  std::optional<std::string> *out,
                                  std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = std::string(key) + " output is null";
        }
        return false;
      }

      std::string value;
      const auto state = ReadContractStringField(input, key, &value);
      if (state == ContractStringFieldState::kMissing)
      {
        *out = std::nullopt;
        return true;
      }
      if (state != ContractStringFieldState::kValid)
      {
        SetContractParseError(error, key, state, "non-empty string");
        return false;
      }
      *out = std::move(value);
      return true;
    }

    std::vector<std::string> ParseStringArray(const nlohmann::json &input,
                                              const char *key,
                                              std::string *error)
    {
      std::vector<std::string> out;
      if (!input.contains(key))
      {
        return out;
      }
      if (!input.at(key).is_array())
      {
        if (error)
        {
          *error = std::string(key) + " must be an array";
        }
        return {};
      }
      for (const auto &entry : input.at(key))
      {
        if (!entry.is_string() || entry.get<std::string>().empty())
        {
          if (error)
          {
            *error = std::string(key) + " entries must be non-empty strings";
          }
          return {};
        }
        out.push_back(entry.get<std::string>());
      }
      return out;
    }

    template <typename EnumT, typename TryParseFn>
    bool ParseEnumStringField(const nlohmann::json &input,
                              std::string_view key,
                              std::string_view field_label,
                              bool required,
                              EnumT default_value,
                              TryParseFn try_parse,
                              std::string_view expected,
                              EnumT *out,
                              std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = std::string(field_label) + " output is null";
        }
        return false;
      }

      std::string raw;
      const auto state = ReadContractStringField(input, key, &raw);
      if (state == ContractStringFieldState::kMissing)
      {
        if (required)
        {
          SetContractParseError(error, field_label, state, expected);
          return false;
        }
        *out = default_value;
        return true;
      }
      if (state != ContractStringFieldState::kValid)
      {
        SetContractParseError(error, field_label, state, expected);
        return false;
      }
      if (!try_parse(raw, out))
      {
        SetContractParseError(error, field_label, ContractStringFieldState::kInvalid, expected);
        return false;
      }
      return true;
    }

  } // namespace

  std::string_view AssetLifecycleStateToString(AssetLifecycleState value)
  {
    switch (value)
    {
    case AssetLifecycleState::kStable:
      return "stable";
    case AssetLifecycleState::kPublished:
      return "published";
    case AssetLifecycleState::kDeprecated:
      return "deprecated";
    case AssetLifecycleState::kDraft:
    default:
      return "draft";
    }
  }

  bool TryParseAssetLifecycleState(std::string_view raw, AssetLifecycleState *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "draft")
    {
      *out = AssetLifecycleState::kDraft;
      return true;
    }
    if (raw == "stable")
    {
      *out = AssetLifecycleState::kStable;
      return true;
    }
    if (raw == "published")
    {
      *out = AssetLifecycleState::kPublished;
      return true;
    }
    if (raw == "deprecated")
    {
      *out = AssetLifecycleState::kDeprecated;
      return true;
    }
    return false;
  }

  std::string_view TemplatePromotionStateToString(TemplatePromotionState value)
  {
    switch (value)
    {
    case TemplatePromotionState::kCandidate:
      return "candidate";
    case TemplatePromotionState::kPublished:
      return "published";
    case TemplatePromotionState::kDeprecated:
      return "deprecated";
    case TemplatePromotionState::kNone:
    default:
      return "none";
    }
  }

  bool TryParseTemplatePromotionState(std::string_view raw, TemplatePromotionState *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "none")
    {
      *out = TemplatePromotionState::kNone;
      return true;
    }
    if (raw == "candidate")
    {
      *out = TemplatePromotionState::kCandidate;
      return true;
    }
    if (raw == "published")
    {
      *out = TemplatePromotionState::kPublished;
      return true;
    }
    if (raw == "deprecated")
    {
      *out = TemplatePromotionState::kDeprecated;
      return true;
    }
    return false;
  }

  bool ValidateAssetLineage(const AssetLineage &lineage, std::string *error)
  {
    if (lineage.asset_id.empty())
    {
      if (error)
      {
        *error = "asset lineage asset_id is required";
      }
      return false;
    }
    if (lineage.branch_id.empty())
    {
      if (error)
      {
        *error = "asset lineage branch_id is required";
      }
      return false;
    }
    if (lineage.revision_id.empty())
    {
      if (error)
      {
        *error = "asset lineage revision_id is required";
      }
      return false;
    }
    return true;
  }

  bool ValidateAssetNarrativeRefs(const AssetNarrativeRefs &refs, std::string *error)
  {
    for (const auto &ref : refs.narrative_refs)
    {
      if (ref.empty())
      {
        if (error)
        {
          *error = "asset narrative_refs entries must be non-empty";
        }
        return false;
      }
    }
    return true;
  }

  bool ValidateAssetManifest(const AssetManifest &manifest, std::string *error)
  {
    if (manifest.manifest_version.empty())
    {
      if (error)
      {
        *error = "asset manifest_version is required";
      }
      return false;
    }
    if (manifest.asset_id.empty())
    {
      if (error)
      {
        *error = "asset asset_id is required";
      }
      return false;
    }
    if (manifest.asset_kind.empty())
    {
      if (error)
      {
        *error = "asset asset_kind is required";
      }
      return false;
    }
    if (manifest.display_name.empty())
    {
      if (error)
      {
        *error = "asset display_name is required";
      }
      return false;
    }
    if (manifest.structure_ref.empty())
    {
      if (error)
      {
        *error = "asset structure_ref is required";
      }
      return false;
    }
    if (!ValidateAssetLineage(manifest.lineage, error))
    {
      return false;
    }
    if (manifest.lineage.asset_id != manifest.asset_id)
    {
      if (error)
      {
        *error = "asset_id must match lineage.asset_id";
      }
      return false;
    }
    if (!ValidateAssetNarrativeRefs(manifest.narrative, error))
    {
      return false;
    }
    return true;
  }

  bool ParseAssetLineage(const nlohmann::json &input,
                         AssetLineage *out,
                         std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "asset lineage output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "asset lineage must be an object";
      }
      return false;
    }

    AssetLineage lineage;
    if (!ParseRequiredStringField(input, "asset_id", &lineage.asset_id, error) ||
        !ParseRequiredStringField(input, "branch_id", &lineage.branch_id, error) ||
        !ParseRequiredStringField(input, "revision_id", &lineage.revision_id, error) ||
        !ParseOptionalStringField(input, "derived_from_asset_id", &lineage.derived_from_asset_id, error) ||
        !ParseOptionalStringField(input, "version_label", &lineage.version_label, error))
    {
      return false;
    }
    lineage.parent_revision_ids = ParseStringArray(input, "parent_revision_ids", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ValidateAssetLineage(lineage, error))
    {
      return false;
    }
    *out = std::move(lineage);
    return true;
  }

  bool ParseAssetNarrativeRefs(const nlohmann::json &input,
                               AssetNarrativeRefs *out,
                               std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "asset narrative output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "asset narrative must be an object";
      }
      return false;
    }

    AssetNarrativeRefs refs;
    refs.narrative_refs = ParseStringArray(input, "narrative_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseOptionalStringField(input, "notes_ref", &refs.notes_ref, error) ||
        !ParseOptionalStringField(input, "documentation_ref", &refs.documentation_ref, error))
    {
      return false;
    }
    if (!ValidateAssetNarrativeRefs(refs, error))
    {
      return false;
    }
    *out = std::move(refs);
    return true;
  }

  bool ParseAssetManifest(const nlohmann::json &input,
                          AssetManifest *out,
                          std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "asset manifest output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "asset manifest must be an object";
      }
      return false;
    }

    AssetManifest manifest;
    if (!ParseRequiredStringField(input, "manifest_version", &manifest.manifest_version, error) ||
        !ParseRequiredStringField(input, "asset_id", &manifest.asset_id, error) ||
        !ParseRequiredStringField(input, "asset_kind", &manifest.asset_kind, error) ||
        !ParseRequiredStringField(input, "display_name", &manifest.display_name, error) ||
        !ParseRequiredStringField(input, "structure_ref", &manifest.structure_ref, error) ||
        !ParseOptionalStringField(input, "workspace_ref", &manifest.workspace_ref, error) ||
        !ParseOptionalStringField(input, "template_ref", &manifest.template_ref, error))
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "lifecycle_state",
                              "lifecycle_state",
                              true,
                              AssetLifecycleState::kDraft,
                              TryParseAssetLifecycleState,
                              "draft|stable|published|deprecated",
                              &manifest.lifecycle_state,
                              error) ||
        !ParseEnumStringField(input,
                              "template_promotion_state",
                              "template_promotion_state",
                              false,
                              TemplatePromotionState::kNone,
                              TryParseTemplatePromotionState,
                              "none|candidate|published|deprecated",
                              &manifest.template_promotion_state,
                              error) ||
        !ParseEnumStringField(input,
                              "deprecation_status",
                              "deprecation_status",
                              false,
                              DeprecationStatus::kActive,
                              TryParseDeprecationStatus,
                              "active|deprecated|disabled",
                              &manifest.deprecation_status,
                              error))
    {
      return false;
    }

    if (!input.contains("lineage"))
    {
      if (error)
      {
        *error = "asset manifest lineage is required";
      }
      return false;
    }
    if (!ParseAssetLineage(input.at("lineage"), &manifest.lineage, error))
    {
      return false;
    }

    if (input.contains("narrative"))
    {
      if (!ParseAssetNarrativeRefs(input.at("narrative"), &manifest.narrative, error))
      {
        return false;
      }
    }

    manifest.capability_refs = ParseStringArray(input, "capability_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    manifest.policy_refs = ParseStringArray(input, "policy_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    manifest.run_refs = ParseStringArray(input, "run_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    manifest.audit_refs = ParseStringArray(input, "audit_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    manifest.tags = ParseStringArray(input, "tags", error);
    if (error && !error->empty())
    {
      return false;
    }

    if (input.contains("metadata"))
    {
      if (!input.at("metadata").is_object())
      {
        if (error)
        {
          *error = "asset metadata must be an object";
        }
        return false;
      }
      manifest.metadata = input.at("metadata");
    }

    if (!ValidateAssetManifest(manifest, error))
    {
      return false;
    }
    *out = std::move(manifest);
    return true;
  }

  nlohmann::json AssetLineageToJson(const AssetLineage &lineage)
  {
    return nlohmann::json{
        {"asset_id", lineage.asset_id},
        {"branch_id", lineage.branch_id},
        {"revision_id", lineage.revision_id},
        {"parent_revision_ids", lineage.parent_revision_ids},
        {"derived_from_asset_id", lineage.derived_from_asset_id ? nlohmann::json(*lineage.derived_from_asset_id) : nlohmann::json(nullptr)},
        {"version_label", lineage.version_label ? nlohmann::json(*lineage.version_label) : nlohmann::json(nullptr)},
    };
  }

  nlohmann::json AssetNarrativeRefsToJson(const AssetNarrativeRefs &refs)
  {
    return nlohmann::json{
        {"narrative_refs", refs.narrative_refs},
        {"notes_ref", refs.notes_ref ? nlohmann::json(*refs.notes_ref) : nlohmann::json(nullptr)},
        {"documentation_ref", refs.documentation_ref ? nlohmann::json(*refs.documentation_ref) : nlohmann::json(nullptr)},
    };
  }

  nlohmann::json AssetManifestToJson(const AssetManifest &manifest)
  {
    return nlohmann::json{
        {"manifest_version", manifest.manifest_version},
        {"asset_id", manifest.asset_id},
        {"asset_kind", manifest.asset_kind},
        {"display_name", manifest.display_name},
        {"lifecycle_state", AssetLifecycleStateToString(manifest.lifecycle_state)},
        {"lineage", AssetLineageToJson(manifest.lineage)},
        {"structure_ref", manifest.structure_ref},
        {"workspace_ref", manifest.workspace_ref ? nlohmann::json(*manifest.workspace_ref) : nlohmann::json(nullptr)},
        {"template_ref", manifest.template_ref ? nlohmann::json(*manifest.template_ref) : nlohmann::json(nullptr)},
        {"template_promotion_state", TemplatePromotionStateToString(manifest.template_promotion_state)},
        {"capability_refs", manifest.capability_refs},
        {"policy_refs", manifest.policy_refs},
        {"run_refs", manifest.run_refs},
        {"audit_refs", manifest.audit_refs},
        {"tags", manifest.tags},
        {"narrative", AssetNarrativeRefsToJson(manifest.narrative)},
        {"metadata", manifest.metadata},
        {"deprecation_status", DeprecationStatusToString(manifest.deprecation_status)},
    };
  }

} // namespace aw::engine::contracts
