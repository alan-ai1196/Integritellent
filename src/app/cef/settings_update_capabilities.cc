#include "app/cef/settings_update_capabilities.h"

#include <algorithm>

#include "integrations/storage_governance.h"
#include "integrations/ui_settings_schema.h"

namespace aw
{

  bool UpdatePluginSettingsCapability(const nlohmann::json &input,
                                      const CapabilityHandlerDeps &deps,
                                      nlohmann::json *out,
                                      std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin settings result output is null";
      }
      return false;
    }
    const auto plugin_id = input.value("plugin_id", "");
    if (plugin_id.empty())
    {
      if (error)
      {
        *error = "plugin_id is required";
      }
      return false;
    }
    if (!input.contains("values") || !input.at("values").is_object())
    {
      if (error)
      {
        *error = "values must be object";
      }
      return false;
    }

    return integrations::UpdatePluginSettingsFromManifest(
        plugin_id,
        input.at("values"),
        deps.load_ui_settings,
        deps.write_ui_settings,
        deps.ensure_plugin_settings_values,
        out,
        error);
  }

  bool UpdateUiSettingsCapability(const nlohmann::json &input,
                                  const CapabilityHandlerDeps &deps,
                                  nlohmann::json *out,
                                  std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "ui settings result output is null";
      }
      return false;
    }

    const bool has_dev_mode = input.contains("developer_mode");
    const bool has_cache_cap = input.contains("offline_cache_max_mhtml_mb");
    const bool has_share_defaults = input.contains("share_defaults");
    const bool has_share_ack = input.contains("share_sensitive_prompt_ack");
    const bool has_render_backend = input.contains("render_backend");
    const bool has_render_auto_fallback = input.contains("render_auto_fallback");
    const bool has_search_engine_template = input.contains("search_engine_url_template");
    const bool has_max_query_chars = input.contains("max_query_chars");
    const bool has_link_open_mode = input.contains("link_open_mode");
    const bool has_locale = input.contains("locale");
    const bool has_dock_mru = input.contains("dock_mru");
    const bool has_storage_governance = input.contains("storage_governance");

    if (!has_dev_mode && !has_cache_cap && !has_share_defaults && !has_share_ack &&
        !has_render_backend && !has_render_auto_fallback &&
        !has_search_engine_template && !has_max_query_chars &&
        !has_link_open_mode && !has_locale && !has_dock_mru &&
        !has_storage_governance)
    {
      if (error)
      {
        *error = "no settings provided";
      }
      return false;
    }

    auto settings = deps.load_ui_settings(nullptr);
    if (has_dev_mode)
    {
      settings["developer_mode"] = input.value("developer_mode", false);
    }
    if (has_cache_cap)
    {
      settings["offline_cache_max_mhtml_mb"] =
          std::max(1, input.value("offline_cache_max_mhtml_mb", 50));
    }
    if (has_share_defaults)
    {
      if (!input.at("share_defaults").is_object())
      {
        if (error)
        {
          *error = "share_defaults must be object";
        }
        return false;
      }
      const auto &defaults = input.at("share_defaults");
      settings["share_defaults"] = nlohmann::json{
          {"include_urls", defaults.value("include_urls", false)},
          {"include_scroll", defaults.value("include_scroll", false)},
          {"include_screenshot", defaults.value("include_screenshot", false)},
          {"include_mhtml", defaults.value("include_mhtml", false)},
      };
    }
    if (has_share_ack)
    {
      settings["share_sensitive_prompt_ack"] =
          input.value("share_sensitive_prompt_ack", false);
    }
    if (has_render_backend)
    {
      std::string backend =
          deps.normalize_render_backend(input.value("render_backend", std::string("auto")));
      if (!deps.is_valid_render_backend(backend))
      {
        if (error)
        {
          *error = "render_backend invalid";
        }
        return false;
      }
      settings["render_backend"] = backend;
    }
    if (has_render_auto_fallback)
    {
      settings["render_auto_fallback"] = input.value("render_auto_fallback", true);
    }
    if (has_search_engine_template)
    {
      if (!input.at("search_engine_url_template").is_string())
      {
        if (error)
        {
          *error = "search_engine_url_template must be string";
        }
        return false;
      }
      settings["search_engine_url_template"] =
          input.at("search_engine_url_template").get<std::string>();
    }
    if (has_max_query_chars)
    {
      if (!input.at("max_query_chars").is_number_integer())
      {
        if (error)
        {
          *error = "max_query_chars must be integer";
        }
        return false;
      }
      const int cap = input.at("max_query_chars").get<int>();
      settings["max_query_chars"] = std::clamp(cap, 64, 4096);
    }
    if (has_link_open_mode)
    {
      if (!input.at("link_open_mode").is_string())
      {
        if (error)
        {
          *error = "link_open_mode must be string";
        }
        return false;
      }
      const auto mode = input.at("link_open_mode").get<std::string>();
      if (mode != "child" && mode != "here")
      {
        if (error)
        {
          *error = "link_open_mode invalid";
        }
        return false;
      }
      settings["link_open_mode"] = mode;
    }
    if (has_locale)
    {
      if (!input.at("locale").is_string())
      {
        if (error)
        {
          *error = "locale must be string";
        }
        return false;
      }
      settings["locale"] =
          integrations::NormalizeLocale(input.at("locale").get<std::string>());
    }
    if (has_dock_mru)
    {
      if (!input.at("dock_mru").is_array())
      {
        if (error)
        {
          *error = "dock_mru must be array";
        }
        return false;
      }
      nlohmann::json stored = nlohmann::json::array();
      for (const auto &entry : input.at("dock_mru"))
      {
        if (entry.is_string())
        {
          stored.push_back(entry.get<std::string>());
        }
      }
      settings["dock_mru"] = stored;
    }
    if (has_storage_governance)
    {
      if (!input.at("storage_governance").is_object())
      {
        if (error)
        {
          *error = "storage_governance must be object";
        }
        return false;
      }
      auto storage = input.at("storage_governance");
      std::string hierarchy_err;
      if (storage.contains("scopes") &&
          !integrations::ValidateStorageQuotaHierarchy(storage.at("scopes"), &hierarchy_err))
      {
        if (error)
        {
          *error = hierarchy_err.empty() ? "invalid storage scopes" : hierarchy_err;
        }
        return false;
      }
      settings["storage_governance"] = storage;
      settings["storage_governance"] = deps.build_storage_governance_json(settings);
    }

    bool normalized_changed = false;
    std::string normalize_err;
    if (!integrations::NormalizeUiSettings(&settings, &normalized_changed, &normalize_err))
    {
      if (error)
      {
        *error = normalize_err.empty() ? "failed to normalize ui settings" : normalize_err;
      }
      return false;
    }
    std::string write_err;
    if (!deps.write_ui_settings(settings, &write_err))
    {
      if (error)
      {
        *error = write_err.empty() ? "failed to write ui settings" : write_err;
      }
      return false;
    }

    *out = nlohmann::json{
        {"developer_mode", settings.value("developer_mode", false)},
        {"offline_cache_max_mhtml_mb", settings.value("offline_cache_max_mhtml_mb", 50)},
        {"share_defaults", settings.value("share_defaults", nlohmann::json::object())},
        {"share_sensitive_prompt_ack", settings.value("share_sensitive_prompt_ack", false)},
        {"settings_schema_version",
         settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion)},
        {"locale", settings.value("locale", std::string(integrations::kDefaultLocale))},
        {"render_backend", settings.value("render_backend", "auto")},
        {"render_auto_fallback", settings.value("render_auto_fallback", true)},
        {"search_engine_url_template", settings.value("search_engine_url_template", "")},
        {"max_query_chars", settings.value("max_query_chars", 512)},
        {"link_open_mode", settings.value("link_open_mode", "child")},
        {"dock_mru", settings.value("dock_mru", nlohmann::json::array())},
        {"storage_governance", deps.build_storage_governance_json(settings)},
        {"normalized_changed", normalized_changed},
    };
    return true;
  }

} // namespace aw
