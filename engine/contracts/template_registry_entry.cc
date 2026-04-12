#include "contracts/template_registry_entry.h"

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

      const auto it = input.find(std::string(key));
      if (it == input.end() || it->is_null())
      {
        *out = std::nullopt;
        return true;
      }
      if (!it->is_string())
      {
        if (error)
        {
          *error = std::string(key) + " must be string or null";
        }
        return false;
      }
      *out = it->get<std::string>();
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

  bool ValidateTemplateRegistryEntry(const TemplateRegistryEntry &entry, std::string *error)
  {
    if (entry.id.empty())
    {
      if (error)
      {
        *error = "template registry entry id is required";
      }
      return false;
    }
    if (entry.name.empty())
    {
      if (error)
      {
        *error = "template registry entry name is required";
      }
      return false;
    }
    if (entry.tab_count < 0 || entry.pane_count < 0)
    {
      if (error)
      {
        *error = "template registry entry tab_count/pane_count must be non-negative";
      }
      return false;
    }
    if (entry.template_kind != "template_release_projection")
    {
      if (error)
      {
        *error = "template registry entry template_kind is invalid";
      }
      return false;
    }
    if (entry.zip_path.empty() || entry.folder_path.empty() || entry.source.empty())
    {
      if (error)
      {
        *error = "template registry entry zip_path, folder_path, and source are required";
      }
      return false;
    }
    return true;
  }

  bool ParseTemplateRegistryEntry(const nlohmann::json &input,
                                  TemplateRegistryEntry *out,
                                  std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "template registry entry output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "template registry entry must be an object";
      }
      return false;
    }

    TemplateRegistryEntry entry;
    if (!ParseRequiredStringField(input, "id", &entry.id, error) ||
        !ParseRequiredStringField(input, "name", &entry.name, error) ||
        !ParseRequiredStringField(input, "zip_path", &entry.zip_path, error) ||
        !ParseRequiredStringField(input, "folder_path", &entry.folder_path, error) ||
        !ParseRequiredStringField(input, "source", &entry.source, error) ||
        !ParseNonNegativeIntField(input, "tab_count", 0, &entry.tab_count, error) ||
        !ParseNonNegativeIntField(input, "pane_count", 0, &entry.pane_count, error) ||
        !ParseOptionalStringField(input, "description", &entry.description, error) ||
        !ParseOptionalStringField(input, "source_asset_ref", &entry.source_asset_ref, error) ||
        !ParseOptionalStringField(input, "source_revision_ref", &entry.source_revision_ref, error) ||
        !ParseOptionalStringField(input, "source_workspace_ref", &entry.source_workspace_ref, error) ||
        !ParseOptionalStringField(input, "readme_path", &entry.readme_path, error) ||
        !ParseOptionalStringField(input, "share_card_path", &entry.share_card_path, error))
    {
      return false;
    }

    entry.template_kind = input.value("template_kind", entry.template_kind);
    if (!input.contains("template_promotion_state") || !input.at("template_promotion_state").is_string())
    {
      if (error)
      {
        *error = "template registry entry template_promotion_state is required";
      }
      return false;
    }
    if (!TryParseTemplatePromotionState(input.at("template_promotion_state").get<std::string>(),
                                        &entry.template_promotion_state))
    {
      if (error)
      {
        *error = "template registry entry template_promotion_state is invalid";
      }
      return false;
    }

    entry.narrative_refs = ParseStringArray(input, "narrative_refs", error);
    if (error && !error->empty())
    {
      return false;
    }

    if (input.contains("included"))
    {
      if (!input.at("included").is_object())
      {
        if (error)
        {
          *error = "template registry entry included must be an object";
        }
        return false;
      }
      const auto &included = input.at("included");
      entry.included.urls = included.value("urls", false);
      entry.included.scroll = included.value("scroll", false);
      entry.included.screenshot = included.value("screenshot", false);
      entry.included.mhtml = included.value("mhtml", false);
    }

    if (!ValidateTemplateRegistryEntry(entry, error))
    {
      return false;
    }
    *out = std::move(entry);
    return true;
  }

  nlohmann::json TemplateRegistryEntryToJson(const TemplateRegistryEntry &entry)
  {
    return nlohmann::json{
        {"id", entry.id},
        {"name", entry.name},
        {"description", entry.description ? nlohmann::json(*entry.description) : nlohmann::json(nullptr)},
        {"tab_count", entry.tab_count},
        {"pane_count", entry.pane_count},
        {"template_kind", entry.template_kind},
        {"template_promotion_state", TemplatePromotionStateToString(entry.template_promotion_state)},
        {"source_asset_ref", entry.source_asset_ref ? nlohmann::json(*entry.source_asset_ref) : nlohmann::json(nullptr)},
        {"source_revision_ref", entry.source_revision_ref ? nlohmann::json(*entry.source_revision_ref) : nlohmann::json(nullptr)},
        {"source_workspace_ref", entry.source_workspace_ref ? nlohmann::json(*entry.source_workspace_ref) : nlohmann::json(nullptr)},
        {"narrative_refs", entry.narrative_refs},
        {"included", nlohmann::json{
                         {"urls", entry.included.urls},
                         {"scroll", entry.included.scroll},
                         {"screenshot", entry.included.screenshot},
                         {"mhtml", entry.included.mhtml},
                     }},
        {"zip_path", entry.zip_path},
        {"folder_path", entry.folder_path},
        {"readme_path", entry.readme_path ? nlohmann::json(*entry.readme_path) : nlohmann::json(nullptr)},
        {"share_card_path", entry.share_card_path ? nlohmann::json(*entry.share_card_path) : nlohmann::json(nullptr)},
        {"source", entry.source},
    };
  }

} // namespace aw::engine::contracts
