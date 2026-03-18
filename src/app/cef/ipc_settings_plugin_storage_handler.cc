#include "app/cef/ipc_settings_plugin_storage_handler.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "integrations/storage_governance.h"
#include "integrations/ui_settings_schema.h"
#include "util/fs.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"

namespace aw
{
  namespace
  {

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

    std::string UrlEncodeComponent(const std::string &value)
    {
      static constexpr char kHex[] = "0123456789ABCDEF";
      std::string out;
      out.reserve(value.size());
      for (unsigned char ch : value)
      {
        const bool is_alpha = std::isalnum(ch) != 0;
        const bool is_unreserved = ch == '-' || ch == '_' || ch == '.' || ch == '~';
        if (is_alpha || is_unreserved)
        {
          out.push_back(static_cast<char>(ch));
          continue;
        }
        out.push_back('%');
        out.push_back(kHex[(ch >> 4) & 0xF]);
        out.push_back(kHex[ch & 0xF]);
      }
      return out;
    }

    void SuccessEnvelope(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                         const std::string &message_type,
                         const std::string &name,
                         nlohmann::json payload,
                         nlohmann::json context = nlohmann::json::object(),
                         nlohmann::json target = nlohmann::json::object(),
                         nlohmann::json meta = nlohmann::json::object(),
                         std::optional<std::string> correlation_id = std::nullopt,
                         std::optional<std::string> causation_id = std::nullopt,
                         const std::string &message_id_prefix = "msg")
    {
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          message_type,
          name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::move(causation_id),
          message_id_prefix);
      callback->Success(util::DumpCanonical(aw::engine::contracts::EnvelopeToJson(envelope)));
    }

    void AppendCapabilityInvocationAudit(const std::string &capability_id,
                                         const nlohmann::json &input,
                                         const nlohmann::json &result,
                                         bool ok,
                                         std::optional<int> error_code,
                                         std::optional<std::string> error,
                                         std::optional<std::string> correlation_id,
                                         std::optional<std::string> causation_id)
    {
      nlohmann::json payload = nlohmann::json::object();
      payload["ok"] = ok;
      payload["capability_id"] = capability_id;
      payload["input"] = input;
      payload["result"] = result;
      if (error_code)
      {
        payload["error_code"] = *error_code;
      }
      if (error && !error->empty())
      {
        payload["error"] = *error;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "event",
          "capability.invoked",
          aw::engine::contracts::EnvelopeSource{"runtime", "capability-plane"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          nlohmann::json{{"capability_id", capability_id}},
          nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
          std::move(payload),
          nlohmann::json{{"source_method", "capability.invoke"}},
          std::move(correlation_id),
          std::move(causation_id),
          "evt");
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "capability"},
          {"kind", "capability.invoked"},
          {"run_id", "capability_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", aw::engine::contracts::EnvelopeToJson(envelope)},
      });
    }

    bool UpdatePluginSettingsCapability(const nlohmann::json &input,
                                        const SettingsPluginStorageDeps &deps,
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

      std::vector<integrations::PluginManifest> manifests;
      std::string load_err;
      if (!integrations::LoadPluginManifests(&manifests, &load_err))
      {
        if (error)
        {
          *error = load_err.empty() ? "failed to load plugins" : load_err;
        }
        return false;
      }
      const auto plugin = deps.find_plugin_manifest(manifests, plugin_id);
      if (!plugin)
      {
        if (error)
        {
          *error = "plugin not found";
        }
        return false;
      }

      auto settings = deps.load_ui_settings(nullptr);
      auto merged = deps.ensure_plugin_settings_values(&settings, *plugin, nullptr);
      const auto &updates = input.at("values");
      for (auto it = updates.begin(); it != updates.end(); ++it)
      {
        const auto schema_it = plugin->settings.fields.find(it.key());
        if (schema_it == plugin->settings.fields.end())
        {
          if (error)
          {
            *error = "unknown key " + it.key();
          }
          return false;
        }
        if (!integrations::ValidatePluginSettingValue(schema_it->second, it.value()))
        {
          if (error)
          {
            *error = "invalid value type for " + it.key();
          }
          return false;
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
        if (error)
        {
          *error = write_err.empty() ? "failed to persist plugin settings" : write_err;
        }
        return false;
      }

      *out = nlohmann::json{
          {"plugin_id", plugin->plugin_id},
          {"schema_version", plugin->settings.schema_version},
          {"values", merged},
      };
      return true;
    }

    bool UpdateUiSettingsCapability(const nlohmann::json &input,
                                    const SettingsPluginStorageDeps &deps,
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

      nlohmann::json resp;
      resp["developer_mode"] = settings.value("developer_mode", false);
      resp["offline_cache_max_mhtml_mb"] = settings.value("offline_cache_max_mhtml_mb", 50);
      resp["share_defaults"] = settings.value("share_defaults", nlohmann::json::object());
      resp["share_sensitive_prompt_ack"] = settings.value("share_sensitive_prompt_ack", false);
      resp["settings_schema_version"] =
          settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion);
      resp["locale"] = settings.value("locale", std::string(integrations::kDefaultLocale));
      resp["render_backend"] = settings.value("render_backend", "auto");
      resp["render_auto_fallback"] = settings.value("render_auto_fallback", true);
      resp["search_engine_url_template"] = settings.value("search_engine_url_template", "");
      resp["max_query_chars"] = settings.value("max_query_chars", 512);
      resp["link_open_mode"] = settings.value("link_open_mode", "child");
      resp["dock_mru"] = settings.value("dock_mru", nlohmann::json::array());
      resp["storage_governance"] = deps.build_storage_governance_json(settings);
      resp["normalized_changed"] = normalized_changed;
      return true;
    }

    bool InvokePluginCommandCapability(const nlohmann::json &input,
                                       nlohmann::json *out,
                                       std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "plugin command result output is null";
        }
        return false;
      }
      const auto plugin_id = input.value("plugin_id", "");
      const auto command_id = input.value("command_id", "");
      if (plugin_id.empty() || command_id.empty())
      {
        if (error)
        {
          *error = "plugin_id and command_id are required";
        }
        return false;
      }

      std::vector<integrations::PluginManifest> manifests;
      std::string load_err;
      if (!integrations::LoadPluginManifests(&manifests, &load_err))
      {
        if (error)
        {
          *error = load_err.empty() ? "failed to load plugins" : load_err;
        }
        return false;
      }

      const auto plugin_it = std::find_if(
          manifests.begin(), manifests.end(),
          [&](const integrations::PluginManifest &manifest)
          { return manifest.plugin_id == plugin_id; });
      if (plugin_it == manifests.end())
      {
        if (error)
        {
          *error = "plugin not found";
        }
        return false;
      }

      const auto command_it = std::find_if(
          plugin_it->commands.begin(), plugin_it->commands.end(),
          [&](const integrations::PluginCommandSpec &command)
          { return command.command_id == command_id; });
      if (command_it == plugin_it->commands.end())
      {
        if (error)
        {
          *error = "plugin command not found";
        }
        return false;
      }

      auto target_url = command_it->target_url;
      if (const auto pane_id = OptionalString(input, "pane_id"))
      {
        const auto encoded = UrlEncodeComponent(*pane_id);
        size_t pos = 0;
        while ((pos = target_url.find("{pane_id}", pos)) != std::string::npos)
        {
          target_url.replace(pos, std::string("{pane_id}").size(), encoded);
          pos += encoded.size();
        }
      }
      if (const auto tab_id = OptionalString(input, "tab_id"))
      {
        const auto encoded = UrlEncodeComponent(*tab_id);
        size_t pos = 0;
        while ((pos = target_url.find("{tab_id}", pos)) != std::string::npos)
        {
          target_url.replace(pos, std::string("{tab_id}").size(), encoded);
          pos += encoded.size();
        }
      }

      *out = nlohmann::json{
          {"plugin_id", plugin_it->plugin_id},
          {"command_id", command_it->command_id},
          {"title", command_it->title},
          {"action", command_it->action},
          {"target_url", target_url},
          {"required_permissions", command_it->required_permissions},
          {"audit_level", command_it->audit_level},
      };
      return true;
    }

  } // namespace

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

    if (method == "registry.getCapability")
    {
      const auto capability_id = params.value("capability_id", "");
      if (capability_id.empty())
      {
        callback->Failure(400, "registry.getCapability: missing capability_id");
        return true;
      }
      aw::engine::runtime::CapabilityRegistry registry;
      std::string registry_err;
      if (!integrations::LoadCapabilityRegistry(&registry, &registry_err))
      {
        callback->Failure(
            500, registry_err.empty() ? "failed to build capability registry" : registry_err.c_str());
        return true;
      }
      const auto descriptor = registry.Find(capability_id);
      if (!descriptor)
      {
        callback->Failure(404, "capability not found");
        return true;
      }
      SuccessEnvelope(callback,
                      "query",
                      "registry.capability.get",
                      nlohmann::json{
                          {"ok", true},
                          {"capability", aw::engine::contracts::CapabilityDescriptorToJson(*descriptor)},
                      },
                      nlohmann::json{{"capability_id", capability_id}},
                      nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                      nlohmann::json{{"source_method", "registry.getCapability"}},
                      std::nullopt,
                      std::nullopt,
                      "qry");
      return true;
    }

    if (method == "capability.invoke")
    {
      const auto capability_id = params.value("capability_id", "");
      if (capability_id.empty())
      {
        callback->Failure(400, "capability.invoke: missing capability_id");
        return true;
      }
      if (params.contains("input") && !params.at("input").is_object())
      {
        callback->Failure(400, "capability.invoke: input must be object");
        return true;
      }
      aw::engine::runtime::CapabilityRegistry registry;
      std::string registry_err;
      if (!integrations::LoadCapabilityRegistry(&registry, &registry_err))
      {
        callback->Failure(
            500, registry_err.empty() ? "failed to build capability registry" : registry_err.c_str());
        return true;
      }
      const auto descriptor = registry.Find(capability_id);
      const auto input = params.value("input", nlohmann::json::object());
      const auto correlation_id = OptionalString(params, "correlation_id");
      if (!descriptor)
      {
        SuccessEnvelope(callback,
                        "command",
                        "capability.invoke",
                        nlohmann::json{
                            {"ok", false},
                            {"capability_id", capability_id},
                            {"input", input},
                            {"error_code", 404},
                            {"error", "capability not found"},
                        },
                        nlohmann::json{{"capability_id", capability_id}},
                        nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                        nlohmann::json{{"source_method", "capability.invoke"}},
                        correlation_id,
                        std::nullopt,
                        "cmd");
        return true;
      }
      bool ok = false;
      nlohmann::json result = nlohmann::json::object();
      std::optional<int> error_code = std::nullopt;
      std::optional<std::string> invoke_error = std::nullopt;
      if (capability_id == "builtin.plugin.settings.update")
      {
        std::string update_err;
        ok = UpdatePluginSettingsCapability(input, deps, &result, &update_err);
        if (!ok)
        {
          error_code = 400;
          invoke_error = update_err.empty() ? std::optional<std::string>("plugin settings update failed")
                                            : std::optional<std::string>(update_err);
        }
      }
      else if (capability_id == "builtin.ui.settings.update")
      {
        std::string update_err;
        ok = UpdateUiSettingsCapability(input, deps, &result, &update_err);
        if (!ok)
        {
          error_code = 400;
          invoke_error = update_err.empty() ? std::optional<std::string>("ui settings update failed")
                                            : std::optional<std::string>(update_err);
        }
      }
      else if (capability_id == "builtin.plugin.command.invoke")
      {
        std::string invoke_cmd_err;
        ok = InvokePluginCommandCapability(input, &result, &invoke_cmd_err);
        if (!ok)
        {
          error_code = 400;
          invoke_error = invoke_cmd_err.empty() ? std::optional<std::string>("plugin command invoke failed")
                                                : std::optional<std::string>(invoke_cmd_err);
        }
      }
      else if (descriptor->provider_type == "plugin")
      {
        std::vector<integrations::PluginManifest> manifests;
        std::string load_err;
        if (!integrations::LoadPluginManifests(&manifests, &load_err))
        {
          ok = false;
          error_code = 500;
          invoke_error = load_err.empty() ? std::optional<std::string>("failed to load plugins")
                                          : std::optional<std::string>(load_err);
        }
        else
        {
          std::string resolve_err;
          ok = integrations::ResolvePluginCapabilityInvocation(
              manifests, capability_id, input, &result, &resolve_err);
          if (!ok)
          {
            error_code = 400;
            invoke_error = resolve_err.empty() ? std::optional<std::string>("plugin capability invoke failed")
                                               : std::optional<std::string>(resolve_err);
          }
        }
      }
      else
      {
        error_code = 501;
        invoke_error = "capability invocation not implemented";
      }

      const auto payload = nlohmann::json{
          {"ok", ok},
          {"capability_id", capability_id},
          {"input", input},
          {"result", result},
          {"error_code", error_code ? nlohmann::json(*error_code) : nlohmann::json(nullptr)},
          {"error", invoke_error ? nlohmann::json(*invoke_error) : nlohmann::json(nullptr)},
      };
      const auto command_envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          "capability.invoke",
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          nlohmann::json{{"capability_id", capability_id}},
          nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
          payload,
          nlohmann::json{
              {"source_method", "capability.invoke"},
              {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(*descriptor)},
          },
          correlation_id,
          std::nullopt,
          "cmd");
      AppendCapabilityInvocationAudit(capability_id,
                                      input,
                                      result,
                                      ok,
                                      error_code,
                                      invoke_error,
                                      correlation_id,
                                      command_envelope.message_id);
      callback->Success(
          util::DumpCanonical(aw::engine::contracts::EnvelopeToJson(command_envelope)));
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
