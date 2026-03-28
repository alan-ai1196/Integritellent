#include "app/cef/ui_settings_query.h"

#include "integrations/ui_settings_schema.h"
#include "util/runtime_paths.h"

namespace aw
{

  IpcResponse BuildUiSettingsQueryResponse(const UiSettingsQueryDeps &deps)
  {
    bool settings_migrated = false;
    auto settings = deps.load_ui_settings ? deps.load_ui_settings(&settings_migrated) : nlohmann::json::object();
    if (settings_migrated && deps.write_ui_settings)
    {
      std::string ignored;
      deps.write_ui_settings(settings, &ignored);
    }

    auto share_defaults = settings.value("share_defaults", nlohmann::json::object());
    if (!share_defaults.is_object())
    {
      share_defaults = nlohmann::json::object();
    }
    nlohmann::json share_defaults_out;
    share_defaults_out["include_urls"] = share_defaults.value("include_urls", false);
    share_defaults_out["include_scroll"] = share_defaults.value("include_scroll", false);
    share_defaults_out["include_screenshot"] = share_defaults.value("include_screenshot", false);
    share_defaults_out["include_mhtml"] = share_defaults.value("include_mhtml", false);

    std::string render_backend =
        deps.normalize_render_backend ? deps.normalize_render_backend(settings.value("render_backend", std::string("auto")))
                                      : settings.value("render_backend", std::string("auto"));
    if (deps.is_valid_render_backend && !deps.is_valid_render_backend(render_backend))
    {
      render_backend = "auto";
    }
    const bool render_auto_fallback = settings.value("render_auto_fallback", true);

    nlohmann::json resp;
    resp["ok"] = true;
    resp["developer_mode"] = settings.value("developer_mode", false);
    resp["offline_cache_max_mhtml_mb"] = settings.value("offline_cache_max_mhtml_mb", 50);
    resp["share_defaults"] = share_defaults_out;
    resp["share_sensitive_prompt_ack"] = settings.value("share_sensitive_prompt_ack", false);
    resp["dev_ui_forced"] = util::IsDevUiForced();
    resp["render_backend"] = render_backend;
    resp["render_auto_fallback"] = render_auto_fallback;
    resp["render_effective"] = deps.get_effective_render_backend_from_command_line
                                   ? deps.get_effective_render_backend_from_command_line()
                                   : std::string();
    resp["render_dx12_present"] = deps.dx12_runtime_present ? deps.dx12_runtime_present() : false;
    resp["render_recommended"] = deps.get_recommended_render_backend
                                     ? deps.get_recommended_render_backend()
                                     : std::string("auto");
    resp["search_engine_url_template"] = settings.value(
        "search_engine_url_template",
        std::string("https://www.bing.com/search?q={query}"));
    resp["max_query_chars"] = settings.value("max_query_chars", 512);
    resp["link_open_mode"] = settings.value("link_open_mode", std::string("child"));
    resp["settings_schema_version"] =
        settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion);
    resp["locale"] =
        settings.value("locale", std::string(integrations::kDefaultLocale));
    resp["supported_locales"] = integrations::SupportedLocalesJson();
    resp["dock_mru"] = nlohmann::json::array();
    if (settings.contains("dock_mru") && settings.at("dock_mru").is_array())
    {
      for (const auto &entry : settings.at("dock_mru"))
      {
        if (entry.is_string())
        {
          resp["dock_mru"].push_back(entry.get<std::string>());
        }
      }
    }
    resp["storage_governance"] = deps.build_storage_governance_json
                                     ? deps.build_storage_governance_json(settings)
                                     : nlohmann::json::object();
    return OkResponse(resp);
  }

} // namespace aw
