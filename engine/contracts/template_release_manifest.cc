#include "contracts/template_release_manifest.h"

#include "contracts/parse_semantics.h"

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

      if (!input.contains(std::string(key)) || input.at(std::string(key)).is_null())
      {
        *out = std::nullopt;
        return true;
      }
      if (!input.at(std::string(key)).is_string())
      {
        if (error)
        {
          *error = std::string(key) + " must be string or null";
        }
        return false;
      }
      *out = input.at(std::string(key)).get<std::string>();
      if (out->has_value() && out->value().empty())
      {
        *out = std::nullopt;
      }
      return true;
    }

    bool ParseNonNegativeIntField(const nlohmann::json &input,
                                  std::string_view key,
                                  int fallback,
                                  int *out,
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
      const auto it = input.find(std::string(key));
      if (it == input.end())
      {
        *out = fallback;
        return true;
      }
      if (!it->is_number_integer())
      {
        if (error)
        {
          *error = std::string(key) + " must be non-negative integer";
        }
        return false;
      }
      *out = it->get<int>();
      if (*out < 0)
      {
        if (error)
        {
          *error = std::string(key) + " must be non-negative integer";
        }
        return false;
      }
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

  } // namespace

  bool ValidateTemplateReleaseManifest(const TemplateReleaseManifest &manifest, std::string *error)
  {
    if (manifest.template_version.empty())
    {
      if (error)
      {
        *error = "template_version is required";
      }
      return false;
    }
    if (manifest.template_kind != "template_release_projection")
    {
      if (error)
      {
        *error = "template_kind is invalid";
      }
      return false;
    }
    if (manifest.name.empty())
    {
      if (error)
      {
        *error = "name is required";
      }
      return false;
    }
    if (manifest.tab_count < 0 || manifest.pane_count < 0)
    {
      if (error)
      {
        *error = "tab_count and pane_count must be non-negative";
      }
      return false;
    }
    for (const auto &ref : manifest.narrative_refs)
    {
      if (ref.empty())
      {
        if (error)
        {
          *error = "narrative_refs entries must be non-empty";
        }
        return false;
      }
    }
    return true;
  }

  bool ParseTemplateReleaseManifest(const nlohmann::json &input,
                                    TemplateReleaseManifest *out,
                                    std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "template release manifest output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "template release manifest must be an object";
      }
      return false;
    }

    TemplateReleaseManifest manifest;
    if (!ParseRequiredStringField(input, "template_version", &manifest.template_version, error) ||
        !ParseRequiredStringField(input, "name", &manifest.name, error) ||
        !ParseNonNegativeIntField(input, "tab_count", 0, &manifest.tab_count, error) ||
        !ParseNonNegativeIntField(input, "pane_count", 0, &manifest.pane_count, error) ||
        !ParseOptionalStringField(input, "description", &manifest.description, error) ||
        !ParseOptionalStringField(input, "workspace_name", &manifest.workspace_name, error) ||
        !ParseOptionalStringField(input, "source_workspace_ref", &manifest.source_workspace_ref, error) ||
        !ParseOptionalStringField(input, "source_asset_ref", &manifest.source_asset_ref, error) ||
        !ParseOptionalStringField(input, "source_revision_ref", &manifest.source_revision_ref, error) ||
        !ParseOptionalStringField(input, "readme_ref", &manifest.readme_ref, error) ||
        !ParseOptionalStringField(input, "share_card_ref", &manifest.share_card_ref, error))
    {
      return false;
    }

    manifest.template_kind = input.value("template_kind", manifest.template_kind);
    if (!input.contains("template_promotion_state") || !input.at("template_promotion_state").is_string())
    {
      if (error)
      {
        *error = "template_promotion_state is required";
      }
      return false;
    }
    if (!TryParseTemplatePromotionState(input.at("template_promotion_state").get<std::string>(),
                                        &manifest.template_promotion_state))
    {
      if (error)
      {
        *error = "template_promotion_state is invalid";
      }
      return false;
    }

    if (input.contains("included"))
    {
      if (!input.at("included").is_object())
      {
        if (error)
        {
          *error = "included must be an object";
        }
        return false;
      }
      const auto &included = input.at("included");
      manifest.included.urls = included.value("urls", false);
      manifest.included.scroll = included.value("scroll", false);
      manifest.included.screenshot = included.value("screenshot", false);
      manifest.included.mhtml = included.value("mhtml", false);
    }

    manifest.narrative_refs = ParseStringArray(input, "narrative_refs", error);
    if (error && !error->empty())
    {
      return false;
    }

    if (!ValidateTemplateReleaseManifest(manifest, error))
    {
      return false;
    }
    *out = std::move(manifest);
    return true;
  }

  nlohmann::json TemplateReleaseManifestToJson(const TemplateReleaseManifest &manifest)
  {
    return nlohmann::json{
        {"template_version", manifest.template_version},
        {"template_kind", manifest.template_kind},
        {"name", manifest.name},
        {"description", manifest.description ? nlohmann::json(*manifest.description) : nlohmann::json(nullptr)},
        {"workspace_name", manifest.workspace_name ? nlohmann::json(*manifest.workspace_name) : nlohmann::json(nullptr)},
        {"tab_count", manifest.tab_count},
        {"pane_count", manifest.pane_count},
        {"template_promotion_state", TemplatePromotionStateToString(manifest.template_promotion_state)},
        {"source_workspace_ref", manifest.source_workspace_ref ? nlohmann::json(*manifest.source_workspace_ref) : nlohmann::json(nullptr)},
        {"source_asset_ref", manifest.source_asset_ref ? nlohmann::json(*manifest.source_asset_ref) : nlohmann::json(nullptr)},
        {"source_revision_ref", manifest.source_revision_ref ? nlohmann::json(*manifest.source_revision_ref) : nlohmann::json(nullptr)},
        {"narrative_refs", manifest.narrative_refs},
        {"readme_ref", manifest.readme_ref ? nlohmann::json(*manifest.readme_ref) : nlohmann::json(nullptr)},
        {"share_card_ref", manifest.share_card_ref ? nlohmann::json(*manifest.share_card_ref) : nlohmann::json(nullptr)},
        {"included", nlohmann::json{
                         {"urls", manifest.included.urls},
                         {"scroll", manifest.included.scroll},
                         {"screenshot", manifest.included.screenshot},
                         {"mhtml", manifest.included.mhtml},
                     }},
    };
  }

} // namespace aw::engine::contracts
