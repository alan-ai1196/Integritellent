#include "app/cef/ipc_settings_plugin_storage_handler.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "integrations/storage_governance.h"
#include "integrations/ui_settings_schema.h"
#include "util/fs.h"
#include "util/runtime_paths.h"

namespace aw
{

  bool HandleSettingsPluginStorageQuery(
      const std::string &method,
      const nlohmann::json &params,
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
      const SettingsPluginStorageDeps &deps)
  {
    if (method == "app.getUiSettings")
    {
      bool settings_migrated = false;
      auto settings = deps.load_ui_settings(&settings_migrated);
      if (settings_migrated)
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
          deps.normalize_render_backend(settings.value("render_backend", std::string("auto")));
      if (!deps.is_valid_render_backend(render_backend))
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
      resp["render_effective"] = deps.get_effective_render_backend_from_command_line();
      resp["render_dx12_present"] = deps.dx12_runtime_present();
      resp["render_recommended"] = deps.get_recommended_render_backend();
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
      resp["storage_governance"] = deps.build_storage_governance_json(settings);
      resp["storage_usage"] = deps.build_storage_usage_json(util::GetAppDataDir());

      callback->Success(resp.dump());
      return true;
    }

    if (method == "app.setUiSettings")
    {
      const bool has_dev_mode = params.contains("developer_mode");
      const bool has_cache_cap = params.contains("offline_cache_max_mhtml_mb");
      const bool has_share_defaults = params.contains("share_defaults");
      const bool has_share_ack = params.contains("share_sensitive_prompt_ack");
      const bool has_render_backend = params.contains("render_backend");
      const bool has_render_auto_fallback = params.contains("render_auto_fallback");
      const bool has_search_engine_template = params.contains("search_engine_url_template");
      const bool has_max_query_chars = params.contains("max_query_chars");
      const bool has_link_open_mode = params.contains("link_open_mode");
      const bool has_locale = params.contains("locale");
      const bool has_dock_mru = params.contains("dock_mru");
      const bool has_storage_governance = params.contains("storage_governance");

      if (!has_dev_mode && !has_cache_cap && !has_share_defaults && !has_share_ack &&
          !has_render_backend && !has_render_auto_fallback &&
          !has_search_engine_template && !has_max_query_chars &&
          !has_link_open_mode && !has_locale && !has_dock_mru &&
          !has_storage_governance)
      {
        callback->Failure(400, "app.setUiSettings: no settings provided");
        return true;
      }

      auto settings = deps.load_ui_settings(nullptr);

      if (has_dev_mode)
      {
        settings["developer_mode"] = params.value("developer_mode", false);
      }

      if (has_cache_cap)
      {
        settings["offline_cache_max_mhtml_mb"] =
            std::max(1, params.value("offline_cache_max_mhtml_mb", 50));
      }

      if (has_share_defaults)
      {
        if (!params.at("share_defaults").is_object())
        {
          callback->Failure(400, "app.setUiSettings: share_defaults must be object");
          return true;
        }
        const auto &defaults = params.at("share_defaults");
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
            params.value("share_sensitive_prompt_ack", false);
      }

      if (has_render_backend)
      {
        std::string backend =
            deps.normalize_render_backend(params.value("render_backend", std::string("auto")));
        if (!deps.is_valid_render_backend(backend))
        {
          callback->Failure(400, "app.setUiSettings: render_backend invalid");
          return true;
        }
        settings["render_backend"] = backend;
      }

      if (has_render_auto_fallback)
      {
        settings["render_auto_fallback"] = params.value("render_auto_fallback", true);
      }

      if (has_search_engine_template)
      {
        if (!params.at("search_engine_url_template").is_string())
        {
          callback->Failure(400, "app.setUiSettings: search_engine_url_template must be string");
          return true;
        }
        settings["search_engine_url_template"] =
            params.at("search_engine_url_template").get<std::string>();
      }

      if (has_max_query_chars)
      {
        if (!params.at("max_query_chars").is_number_integer())
        {
          callback->Failure(400, "app.setUiSettings: max_query_chars must be integer");
          return true;
        }
        const int cap = params.at("max_query_chars").get<int>();
        settings["max_query_chars"] = std::clamp(cap, 64, 4096);
      }

      if (has_link_open_mode)
      {
        if (!params.at("link_open_mode").is_string())
        {
          callback->Failure(400, "app.setUiSettings: link_open_mode must be string");
          return true;
        }
        const auto mode = params.at("link_open_mode").get<std::string>();
        if (mode != "child" && mode != "here")
        {
          callback->Failure(400, "app.setUiSettings: link_open_mode invalid");
          return true;
        }
        settings["link_open_mode"] = mode;
      }

      if (has_locale)
      {
        if (!params.at("locale").is_string())
        {
          callback->Failure(400, "app.setUiSettings: locale must be string");
          return true;
        }
        settings["locale"] =
            integrations::NormalizeLocale(params.at("locale").get<std::string>());
      }

      if (has_dock_mru)
      {
        if (!params.at("dock_mru").is_array())
        {
          callback->Failure(400, "app.setUiSettings: dock_mru must be array");
          return true;
        }
        nlohmann::json stored = nlohmann::json::array();
        for (const auto &entry : params.at("dock_mru"))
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
        if (!params.at("storage_governance").is_object())
        {
          callback->Failure(400, "app.setUiSettings: storage_governance must be object");
          return true;
        }
        auto storage = params.at("storage_governance");
        std::string hierarchy_err;
        if (storage.contains("scopes") &&
            !integrations::ValidateStorageQuotaHierarchy(storage.at("scopes"), &hierarchy_err))
        {
          callback->Failure(400, hierarchy_err.empty()
                                     ? "app.setUiSettings: invalid storage scopes"
                                     : hierarchy_err.c_str());
          return true;
        }
        settings["storage_governance"] = storage;
        settings["storage_governance"] = deps.build_storage_governance_json(settings);
      }

      bool normalized_changed = false;
      std::string err;
      if (!integrations::NormalizeUiSettings(&settings, &normalized_changed, &err))
      {
        callback->Failure(500, err.empty() ? "failed to normalize ui settings" : err.c_str());
        return true;
      }
      if (!deps.write_ui_settings(settings, &err))
      {
        callback->Failure(500, err.empty() ? "failed to write ui settings" : err);
        return true;
      }

      nlohmann::json resp;
      resp["ok"] = true;
      if (has_dev_mode)
      {
        resp["developer_mode"] = settings.value("developer_mode", false);
      }
      if (has_cache_cap)
      {
        resp["offline_cache_max_mhtml_mb"] = settings.value("offline_cache_max_mhtml_mb", 50);
      }
      if (has_share_defaults)
      {
        resp["share_defaults"] = settings.value("share_defaults", nlohmann::json::object());
      }
      if (has_share_ack)
      {
        resp["share_sensitive_prompt_ack"] = settings.value("share_sensitive_prompt_ack", false);
      }
      if (has_locale || normalized_changed)
      {
        resp["locale"] = settings.value("locale", std::string(integrations::kDefaultLocale));
        resp["settings_schema_version"] =
            settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion);
      }
      if (has_render_backend)
      {
        resp["render_backend"] = settings.value("render_backend", "auto");
      }
      if (has_render_auto_fallback)
      {
        resp["render_auto_fallback"] = settings.value("render_auto_fallback", true);
      }
      if (has_search_engine_template)
      {
        resp["search_engine_url_template"] = settings.value("search_engine_url_template", "");
      }
      if (has_max_query_chars)
      {
        resp["max_query_chars"] = settings.value("max_query_chars", 512);
      }
      if (has_link_open_mode)
      {
        resp["link_open_mode"] = settings.value("link_open_mode", "child");
      }
      if (has_dock_mru)
      {
        resp["dock_mru"] = settings.value("dock_mru", nlohmann::json::array());
      }
      if (has_storage_governance)
      {
        resp["storage_governance"] = deps.build_storage_governance_json(settings);
      }

      callback->Success(resp.dump());
      return true;
    }

    if (method == "registry.listPlugins")
    {
      std::vector<integrations::PluginManifest> manifests;
      std::string load_err;
      if (!integrations::LoadPluginManifests(&manifests, &load_err))
      {
        callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
        return true;
      }
      auto settings = deps.load_ui_settings(nullptr);
      bool settings_changed = false;
      nlohmann::json resp;
      resp["ok"] = true;
      resp["plugins"] = nlohmann::json::array();
      for (const auto &manifest : manifests)
      {
        auto row = integrations::PluginManifestToJson(manifest);
        row["settings_values"] =
            deps.ensure_plugin_settings_values(&settings, manifest, &settings_changed);
        resp["plugins"].push_back(std::move(row));
      }
      if (settings_changed)
      {
        std::string write_err;
        if (!deps.write_ui_settings(settings, &write_err))
        {
          callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                   : write_err.c_str());
          return true;
        }
      }
      if (!load_err.empty())
      {
        resp["warning"] = load_err;
      }
      callback->Success(resp.dump());
      return true;
    }

    if (method == "registry.listCapabilities")
    {
      aw::engine::runtime::CapabilityRegistry registry;
      std::string registry_err;
      if (!integrations::LoadCapabilityRegistry(&registry, &registry_err))
      {
        callback->Failure(
            500, registry_err.empty() ? "failed to build capability registry" : registry_err.c_str());
        return true;
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["capabilities"] = nlohmann::json::array();
      for (const auto &descriptor : registry.List())
      {
        resp["capabilities"].push_back(
            aw::engine::contracts::CapabilityDescriptorToJson(descriptor));
      }
      callback->Success(resp.dump());
      return true;
    }

    if (method == "plugin.settings.get")
    {
      const auto plugin_id = params.value("plugin_id", "");
      if (plugin_id.empty())
      {
        callback->Failure(400, "plugin.settings.get: missing plugin_id");
        return true;
      }

      std::vector<integrations::PluginManifest> manifests;
      std::string load_err;
      if (!integrations::LoadPluginManifests(&manifests, &load_err))
      {
        callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
        return true;
      }
      const auto plugin = deps.find_plugin_manifest(manifests, plugin_id);
      if (!plugin)
      {
        callback->Failure(404, "plugin not found");
        return true;
      }
      auto settings = deps.load_ui_settings(nullptr);
      bool settings_changed = false;
      const auto values =
          deps.ensure_plugin_settings_values(&settings, *plugin, &settings_changed);
      if (settings_changed)
      {
        std::string write_err;
        if (!deps.write_ui_settings(settings, &write_err))
        {
          callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                   : write_err.c_str());
          return true;
        }
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["plugin_id"] = plugin->plugin_id;
      resp["schema_version"] = plugin->settings.schema_version;
      resp["values"] = values;
      callback->Success(resp.dump());
      return true;
    }

    if (method == "plugin.settings.set")
    {
      const auto plugin_id = params.value("plugin_id", "");
      if (plugin_id.empty())
      {
        callback->Failure(400, "plugin.settings.set: missing plugin_id");
        return true;
      }
      if (!params.contains("values") || !params.at("values").is_object())
      {
        callback->Failure(400, "plugin.settings.set: values must be object");
        return true;
      }

      std::vector<integrations::PluginManifest> manifests;
      std::string load_err;
      if (!integrations::LoadPluginManifests(&manifests, &load_err))
      {
        callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
        return true;
      }
      const auto plugin = deps.find_plugin_manifest(manifests, plugin_id);
      if (!plugin)
      {
        callback->Failure(404, "plugin not found");
        return true;
      }

      auto settings = deps.load_ui_settings(nullptr);
      auto merged = deps.ensure_plugin_settings_values(&settings, *plugin, nullptr);
      const auto &updates = params.at("values");
      for (auto it = updates.begin(); it != updates.end(); ++it)
      {
        const auto schema_it = plugin->settings.fields.find(it.key());
        if (schema_it == plugin->settings.fields.end())
        {
          callback->Failure(400, ("plugin.settings.set: unknown key " + it.key()).c_str());
          return true;
        }
        if (!integrations::ValidatePluginSettingValue(schema_it->second, it.value()))
        {
          callback->Failure(
              400, ("plugin.settings.set: invalid value type for " + it.key()).c_str());
          return true;
        }
        merged[it.key()] = it.value();
      }
      merged = integrations::NormalizePluginSettings(*plugin, merged);

      settings["plugin_settings"][plugin->plugin_id] = nlohmann::json{
          {"schema_version", plugin->settings.schema_version},
          {"values", merged},
      };
      std::string write_err;
      if (!deps.write_ui_settings(settings, &write_err))
      {
        callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                 : write_err.c_str());
        return true;
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["plugin_id"] = plugin->plugin_id;
      resp["schema_version"] = plugin->settings.schema_version;
      resp["values"] = merged;
      callback->Success(resp.dump());
      return true;
    }

    if (method == "storage.getGovernance")
    {
      const auto settings = deps.load_ui_settings(nullptr);
      const auto cfg = integrations::ParseStorageQuotaConfig(settings);
      const auto appdata_dir = util::GetAppDataDir();
      const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

      nlohmann::json resp;
      resp["ok"] = true;
      resp["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
      resp["usage"] = deps.build_storage_usage_json(appdata_dir);
      resp["over_quota"] = plan.over_quota;
      resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
      resp["degraded_mode"] = cfg.degraded_mode;
      resp["candidates"] = nlohmann::json::array();
      for (const auto &candidate : plan.candidates)
      {
        resp["candidates"].push_back(nlohmann::json{
            {"category", candidate.category},
            {"path", candidate.path.string()},
            {"bytes", static_cast<int64_t>(candidate.bytes)},
        });
      }
      callback->Success(resp.dump());
      return true;
    }

    if (method == "storage.runGc")
    {
      const bool approve = params.value("approve", false);
      const bool ignore = params.value("ignore", false);
      auto settings = deps.load_ui_settings(nullptr);
      auto cfg = integrations::ParseStorageQuotaConfig(settings);
      const auto appdata_dir = util::GetAppDataDir();
      const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

      nlohmann::json resp;
      resp["ok"] = true;
      resp["over_quota"] = plan.over_quota;
      resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
      resp["applied"] = false;
      resp["ignored"] = false;

      if (ignore)
      {
        cfg.degraded_mode = true;
        settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
        std::string write_err;
        if (!deps.write_ui_settings(settings, &write_err))
        {
          callback->Failure(500, write_err.empty() ? "failed to persist storage settings"
                                                   : write_err.c_str());
          return true;
        }
        resp["ignored"] = true;
        resp["degraded_mode"] = true;
        callback->Success(resp.dump());
        return true;
      }

      if (approve && plan.over_quota)
      {
        size_t deleted_entries = 0;
        uint64_t freed_bytes = 0;
        std::string gc_err;
        const bool prefer_recycle_bin =
#ifdef _WIN32
            true;
#else
            false;
#endif
        if (!integrations::ApplyStorageGcPlan(
                plan, prefer_recycle_bin, &deleted_entries, &freed_bytes, &gc_err))
        {
          callback->Failure(500, gc_err.empty() ? "gc failed" : gc_err.c_str());
          return true;
        }
        resp["applied"] = true;
        resp["deleted_entries"] = static_cast<int64_t>(deleted_entries);
        resp["freed_bytes"] = static_cast<int64_t>(freed_bytes);
      }

      const auto usage_after = integrations::ComputeStorageUsage(appdata_dir);
      if (usage_after.total_bytes > cfg.global_limit_bytes)
      {
        cfg.degraded_mode = true;
      }
      settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
      std::string write_err;
      if (!deps.write_ui_settings(settings, &write_err))
      {
        callback->Failure(500, write_err.empty() ? "failed to persist storage settings"
                                                 : write_err.c_str());
        return true;
      }
      resp["degraded_mode"] = cfg.degraded_mode;
      resp["usage"] = deps.build_storage_usage_json(appdata_dir);
      callback->Success(resp.dump());
      return true;
    }

    return false;
  }

} // namespace aw
