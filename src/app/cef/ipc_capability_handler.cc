#include "app/cef/ipc_capability_handler.h"

#include "app/cef/agent_action_command.h"
#include "app/cef/agent_audit_config_command.h"
#include "app/cef/agent_replay_command.h"
#include "app/cef/agent_state_query.h"
#include "app/cef/event_stream_query.h"
#include "app/cef/plugin_registry_query.h"
#include "app/cef/storage_gc_command.h"
#include "app/cef/storage_governance_query.h"
#include "app/cef/ui_settings_query.h"
#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "audit/action_log.h"
#include "contracts/action_envelope.h"
#include "contracts/envelope.h"
#include "policy/policy_decision.h"
#include "policy/policy_subject_descriptor.h"
#include "integrations/collab_command_service.h"
#include "integrations/collab_query_service.h"
#include "integrations/collab_session_registry.h"
#include "integrations/storage_governance.h"
#include "integrations/ui_settings_schema.h"
#include "store/store_worker.h"
#include "util/json.h"
#include "util/json_canon.h"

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

    std::string NowIsoUtc()
    {
      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);

      std::tm tm{};
      gmtime_s(&tm, &now_t);

      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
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

    std::vector<std::string> OptionalStringArray(const nlohmann::json &input, const char *key)
    {
      std::vector<std::string> out;
      if (!input.contains(key) || !input.at(key).is_array())
      {
        return out;
      }
      for (const auto &entry : input.at(key))
      {
        if (entry.is_string())
        {
          out.push_back(entry.get<std::string>());
        }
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
                         const std::string &message_id_prefix = "msg",
                         std::optional<std::string> trace_id = std::nullopt)
    {
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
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

      return integrations::ResolvePluginCommandInvocation(
          plugin_id,
          command_id,
          input,
          out,
          error);
    }

    std::vector<std::string> JsonArrayToStrings(const nlohmann::json &value)
    {
      std::vector<std::string> out;
      if (!value.is_array())
      {
        return out;
      }
      for (const auto &item : value)
      {
        if (item.is_string())
        {
          out.push_back(item.get<std::string>());
        }
      }
      return out;
    }

    nlohmann::json CollabSessionCommandResult(const integrations::CollabSessionState &session,
                                             const std::string &role = std::string())
    {
      nlohmann::json result = integrations::SerializeCollabSessionState(session);
      result["transport"] = "lan-sim";
      if (!role.empty())
      {
        result["role"] = role;
      }
      return result;
    }

    bool ParseCollabEvent(const nlohmann::json &value,
                          integrations::CollabEvent *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "event output is null";
        }
        return false;
      }
      if (!value.is_object())
      {
        if (error)
        {
          *error = "event must be object";
        }
        return false;
      }
      const auto type = value.value("type", "");
      const auto pane_id = value.value("pane_id", "");
      if (type.empty() || pane_id.empty())
      {
        if (error)
        {
          *error = "event requires type and pane_id";
        }
        return false;
      }
      if (type != "navigate" && type != "scroll" && type != "link_click")
      {
        if (error)
        {
          *error = "event type must be navigate|scroll|link_click";
        }
        return false;
      }
      out->type = type;
      out->pane_id = pane_id;
      out->url = value.value("url", "");
      out->scroll_y = value.value("scroll_y", 0.0);
      out->ts_ms = value.value("ts_ms", 0ll);
      if ((type == "navigate" || type == "link_click") && out->url.empty())
      {
        if (error)
        {
          *error = "navigate/link_click event requires url";
        }
        return false;
      }
      return true;
    }

    bool ResolveCapabilityDescriptor(const std::string &capability_id,
                                     aw::engine::runtime::CapabilityRegistry *registry,
                                     aw::engine::contracts::CapabilityDescriptor *descriptor,
                                     std::string *error)
    {
      if (!registry || !descriptor)
      {
        if (error)
        {
          *error = "capability resolution output is null";
        }
        return false;
      }
      std::string registry_err;
      if (!integrations::LoadCapabilityRegistry(registry, &registry_err))
      {
        if (error)
        {
          *error = registry_err.empty() ? "failed to build capability registry" : registry_err;
        }
        return false;
      }
      const auto found = registry->Find(capability_id);
      if (!found)
      {
        if (error)
        {
          *error = "capability not found";
        }
        return false;
      }
      *descriptor = *found;
      return true;
    }

    aw::engine::policy::PolicyRuntimeContext BuildPolicyRuntimeContext(
        const std::string &provider_kind,
        const std::string &provider_id,
        const nlohmann::json &params,
        const aw::engine::contracts::CapabilityStorageProfile &storage_profile,
        const CapabilityHandlerDeps &deps,
        std::string *error)
    {
      aw::engine::policy::PolicyRuntimeContext context;
      context.actor = params.value(
          "actor",
          provider_kind == "plugin"
              ? "local_plugin:" + provider_id
              : std::string("local_user"));
      const auto actor_grants = OptionalStringArray(params, "actor_grants");
      if (!actor_grants.empty())
      {
        context.actor_grants = actor_grants;
      }
      const auto policy_allows = OptionalStringArray(params, "policy_allows");
      if (!policy_allows.empty())
      {
        context.policy_allows = policy_allows;
      }
      const auto context_overrides = OptionalStringArray(params, "context_overrides");
      if (!context_overrides.empty())
      {
        context.context_overrides = context_overrides;
      }
      if (provider_kind == "plugin")
      {
        std::vector<std::string> declared_permissions;
        std::string permission_err;
        if (!integrations::ResolvePluginDeclaredPermissions(provider_id, &declared_permissions, &permission_err))
        {
          if (error)
          {
            *error = permission_err.empty() ? "policy failed to resolve plugin permissions" : permission_err;
          }
          return context;
        }
        context.declared_permissions = declared_permissions;
        if (!context.actor_grants.has_value())
        {
          context.actor_grants = declared_permissions;
        }
      }

      if (params.contains("audit_sink_available") && params.at("audit_sink_available").is_boolean())
      {
        context.audit_sink_available = params.at("audit_sink_available").get<bool>();
      }

      const auto requested_storage_classes = OptionalStringArray(params, "requested_storage_classes");
      if (!requested_storage_classes.empty())
      {
        context.requested_storage_classes = requested_storage_classes;
      }
      else
      {
        context.requested_storage_classes = storage_profile.allowed_classes;
      }

      if (params.contains("persistent_write_requested") && params.at("persistent_write_requested").is_boolean())
      {
        context.persistent_write_requested = params.at("persistent_write_requested").get<bool>();
      }
      else
      {
        context.persistent_write_requested =
            storage_profile.persistence_mode != "none";
      }

      context.policy_refs_used = {"policy.default.local-runtime"};
      const auto settings = deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
      context.storage_degraded_mode = integrations::ShouldBlockNewPersistentAssets(
          integrations::ParseStorageQuotaConfig(settings));
      return context;
    }

    bool TryEvaluatePolicySubject(const aw::engine::policy::PolicySubjectDescriptor &subject,
                                  const nlohmann::json &params,
                                  const CapabilityHandlerDeps &deps,
                                  aw::engine::policy::PolicyDecision *out,
                                  std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "policy decision output is null";
        }
        return false;
      }
      auto context = BuildPolicyRuntimeContext(
          subject.provider_kind,
          subject.provider_id,
          params,
          subject.storage_profile,
          deps,
          error);
      if (error && !error->empty())
      {
        return false;
      }
      *out = aw::engine::policy::EvaluatePolicyDecision(subject, context);
      return true;
    }

    bool EnforcePolicySubjectDecision(const std::string &source_method,
                                      const aw::engine::policy::PolicySubjectDescriptor &subject,
                                      const nlohmann::json &params,
                                      const CapabilityHandlerDeps &deps,
                                      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)
    {
      std::string decision_err;
      aw::engine::policy::PolicyDecision decision;
      if (!TryEvaluatePolicySubject(subject, params, deps, &decision, &decision_err))
      {
        callback->Failure(500, decision_err.c_str());
        return false;
      }
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", NowIsoUtc()},
          {"level", "audit"},
          {"channel", "policy"},
          {"kind", "capability.policy_decision"},
          {"run_id", "policy_decision"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", nlohmann::json{
              {"source_method", source_method},
              {"subject", aw::engine::policy::PolicySubjectDescriptorToJson(subject)},
              {"decision", aw::engine::policy::PolicyDecisionToJson(decision)},
          }},
      });

      if (decision.allow)
      {
        return true;
      }

      std::string denial = "policy denied";
      if (!decision.denial_reasons.empty())
      {
        denial += ": " + decision.denial_reasons.front();
      }
      callback->Failure(403, denial.c_str());
      return false;
    }

    bool EnforcePolicyDecision(const std::string &source_method,
                               const aw::engine::contracts::CapabilityDescriptor &descriptor,
                               const nlohmann::json &params,
                               const CapabilityHandlerDeps &deps,
                               CefRefPtr<CefMessageRouterBrowserSide::Callback> callback)
    {
      return EnforcePolicySubjectDecision(
          source_method,
          aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
          params,
          deps,
          callback);
    }

    void HandleCapabilityInvoke(const std::string &capability_id,
                                const nlohmann::json &params,
                                CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                const CapabilityHandlerDeps &deps)
    {
      aw::engine::runtime::CapabilityRegistry registry;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string resolve_err;
      if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
      {
        callback->Failure(500, resolve_err.c_str());
        return;
      }
      if (!EnforcePolicyDecision("capability.invoke", descriptor, params, deps, callback))
      {
        return;
      }

      const auto input = params.value("input", nlohmann::json::object());
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
      bool ok = false;
      nlohmann::json result = nlohmann::json::object();
      std::optional<int> error_code = std::nullopt;
      std::optional<std::string> invoke_error = std::nullopt;

      if (capability_id == "builtin.plugin.settings.update")
      {
        integrations::SettingsDescriptor settings_descriptor;
        std::string settings_err;
        if (!integrations::ResolvePluginSettingsDescriptor(
                input.value("plugin_id", std::string()),
                &settings_descriptor,
                &settings_err))
        {
          error_code = 400;
          invoke_error = settings_err.empty() ? std::optional<std::string>("plugin settings descriptor not found")
                                              : std::optional<std::string>(settings_err);
        }
        else if (!EnforcePolicySubjectDecision(
                     "capability.invoke.plugin_settings",
                     aw::engine::policy::MakePolicySubjectDescriptor(
                         settings_descriptor,
                         "settings_write",
                         input.value("scope", std::string("plugin"))),
                     params,
                     deps,
                     callback))
        {
          return;
        }
        else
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
        integrations::CommandDescriptor command_descriptor;
        std::string command_err;
        if (!integrations::ResolvePluginCommandDescriptor(
                input.value("plugin_id", std::string()),
                input.value("command_id", std::string()),
                &command_descriptor,
                &command_err))
        {
          error_code = 400;
          invoke_error = command_err.empty() ? std::optional<std::string>("plugin command descriptor not found")
                                             : std::optional<std::string>(command_err);
        }
        else if (!EnforcePolicySubjectDecision(
                     "capability.invoke.plugin_command",
                     aw::engine::policy::MakePolicySubjectDescriptor(command_descriptor),
                     params,
                     deps,
                     callback))
        {
          return;
        }
        else if (command_descriptor.command_kind == "invoke_capability" &&
                 !command_descriptor.target_ref.empty())
        {
          aw::engine::runtime::CapabilityRegistry nested_registry;
          aw::engine::contracts::CapabilityDescriptor nested_descriptor;
          std::string nested_err;
          if (!ResolveCapabilityDescriptor(command_descriptor.target_ref,
                                           &nested_registry,
                                           &nested_descriptor,
                                           &nested_err))
          {
            error_code = 404;
            invoke_error = nested_err.empty() ? std::optional<std::string>("plugin command target capability not found")
                                              : std::optional<std::string>(nested_err);
          }
          else if (!EnforcePolicyDecision(
                       "capability.invoke.plugin_command.target",
                       nested_descriptor,
                       params,
                       deps,
                       callback))
          {
            return;
          }
        }

        if (!invoke_error.has_value())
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
      }
      else if (capability_id == "builtin.plugin.context_action.invoke")
      {
        integrations::ContextActionDescriptor action_descriptor;
        std::string action_err;
        if (!integrations::ResolvePluginContextActionDescriptor(
                input.value("plugin_id", std::string()),
                input.value("action_id", std::string()),
                &action_descriptor,
                &action_err))
        {
          error_code = 400;
          invoke_error = action_err.empty() ? std::optional<std::string>("plugin context action descriptor not found")
                                            : std::optional<std::string>(action_err);
        }
        else if (!EnforcePolicySubjectDecision(
                     "capability.invoke.plugin_context_action",
                     aw::engine::policy::MakePolicySubjectDescriptor(action_descriptor),
                     params,
                     deps,
                     callback))
        {
          return;
        }
        else
        {
          if (!action_descriptor.command_ref.empty())
          {
            integrations::CommandDescriptor command_descriptor;
            std::string command_err;
            if (!integrations::ResolvePluginCommandDescriptor(
                    action_descriptor.plugin_id,
                    action_descriptor.command_ref,
                    &command_descriptor,
                    &command_err))
            {
              error_code = 400;
              invoke_error = command_err.empty() ? std::optional<std::string>("plugin context action command not found")
                                                 : std::optional<std::string>(command_err);
            }
            else if (!EnforcePolicySubjectDecision(
                         "capability.invoke.plugin_context_action.command",
                         aw::engine::policy::MakePolicySubjectDescriptor(command_descriptor),
                         params,
                         deps,
                         callback))
            {
              return;
            }
            else if (command_descriptor.command_kind == "invoke_capability" &&
                     !command_descriptor.target_ref.empty())
            {
              aw::engine::runtime::CapabilityRegistry nested_registry;
              aw::engine::contracts::CapabilityDescriptor nested_descriptor;
              std::string nested_err;
              if (!ResolveCapabilityDescriptor(command_descriptor.target_ref,
                                               &nested_registry,
                                               &nested_descriptor,
                                               &nested_err))
              {
                error_code = 404;
                invoke_error = nested_err.empty() ? std::optional<std::string>("plugin context action target capability not found")
                                                  : std::optional<std::string>(nested_err);
              }
              else if (!EnforcePolicyDecision(
                           "capability.invoke.plugin_context_action.target",
                           nested_descriptor,
                           params,
                           deps,
                           callback))
              {
                return;
              }
            }
          }
          else if (!action_descriptor.capability_ref.empty())
          {
            aw::engine::runtime::CapabilityRegistry nested_registry;
            aw::engine::contracts::CapabilityDescriptor nested_descriptor;
            std::string nested_err;
            if (!ResolveCapabilityDescriptor(action_descriptor.capability_ref,
                                             &nested_registry,
                                             &nested_descriptor,
                                             &nested_err))
            {
              error_code = 404;
              invoke_error = nested_err.empty() ? std::optional<std::string>("plugin context action target capability not found")
                                                : std::optional<std::string>(nested_err);
            }
            else if (!EnforcePolicyDecision(
                         "capability.invoke.plugin_context_action.target",
                         nested_descriptor,
                         params,
                         deps,
                         callback))
            {
              return;
            }
          }
        }

        if (!invoke_error.has_value())
        {
          std::string invoke_action_err;
          ok = integrations::ResolvePluginContextActionInvocation(
              input.value("plugin_id", std::string()),
              input.value("action_id", std::string()),
              input,
              &result,
              &invoke_action_err);
          if (!ok)
          {
            error_code = 400;
            invoke_error = invoke_action_err.empty() ? std::optional<std::string>("plugin context action invoke failed")
                                                     : std::optional<std::string>(invoke_action_err);
          }
        }
      }
      else if (capability_id == "builtin.collab.session.host.start")
      {
        integrations::CollabSessionState session;
        std::string collab_err;
        ok = integrations::StartCollabSession(
            input.value("host_name", std::string("Host")),
            input.contains("site_allowlist") ? JsonArrayToStrings(input.at("site_allowlist"))
                                             : std::vector<std::string>{},
            input.contains("site_denylist") ? JsonArrayToStrings(input.at("site_denylist"))
                                            : std::vector<std::string>{},
            deps.now_unix_ms ? deps.now_unix_ms() : 0,
            &session,
            &collab_err);
        if (ok)
        {
          result = CollabSessionCommandResult(session, "host");
        }
        else
        {
          error_code = 400;
          invoke_error = collab_err.empty() ? std::optional<std::string>("collab host start failed")
                                            : std::optional<std::string>(collab_err);
        }
      }
      else if (capability_id == "builtin.collab.session.pair")
      {
        integrations::CollabSessionState session;
        std::string collab_err;
        ok = integrations::PairCollabSession(
            input.value("session_id", std::string()),
            input.value("pairing_code", std::string()),
            deps.now_unix_ms ? deps.now_unix_ms() : 0,
            &session,
            &collab_err);
        if (ok)
        {
          result = CollabSessionCommandResult(session, "guest");
        }
        else
        {
          error_code = collab_err == "session not found" ? 404 : 400;
          invoke_error = collab_err.empty() ? std::optional<std::string>("collab pair failed")
                                            : std::optional<std::string>(collab_err);
        }
      }
      else if (capability_id == "builtin.collab.session.policy.set")
      {
        integrations::CollabSessionState session;
        std::string collab_err;
        const std::optional<std::vector<std::string>> allowlist =
            input.contains("site_allowlist")
                ? std::optional<std::vector<std::string>>(JsonArrayToStrings(input.at("site_allowlist")))
                : std::nullopt;
        const std::optional<std::vector<std::string>> denylist =
            input.contains("site_denylist")
                ? std::optional<std::vector<std::string>>(JsonArrayToStrings(input.at("site_denylist")))
                : std::nullopt;
        ok = integrations::SetCollabSitePolicies(
            input.value("session_id", std::string()),
            allowlist,
            denylist,
            deps.now_unix_ms ? deps.now_unix_ms() : 0,
            &session,
            &collab_err);
        if (ok)
        {
          result = CollabSessionCommandResult(session);
        }
        else
        {
          error_code = collab_err == "session not found" ? 404 : 400;
          invoke_error = collab_err.empty() ? std::optional<std::string>("collab policy update failed")
                                            : std::optional<std::string>(collab_err);
        }
      }
      else if (capability_id == "builtin.collab.env.access.request")
      {
        integrations::EnvAccessRequest request;
        request.pane_id = input.value("pane_id", std::string());
        request.env_id = input.value("env_id", std::string());
        request.requested_scope = input.value("scope", std::string("once"));
        request.requested_mode = input.value("mode", std::string("ro"));
        request.host_confirmed_upgrade = input.value("host_confirmed_upgrade", false);
        integrations::EnvAccessDecision decision;
        integrations::CollabSessionState session;
        std::string collab_err;
        ok = integrations::RequestCollabEnvAccess(
            input.value("session_id", std::string()),
            request,
            deps.now_unix_ms ? deps.now_unix_ms() : 0,
            &decision,
            &session,
            &collab_err);
        if (ok)
        {
          result = nlohmann::json{
              {"session_id", session.session_id},
              {"pane_id", request.pane_id},
              {"env_id", request.env_id},
              {"scope", decision.granted_scope},
              {"mode", decision.granted_mode},
              {"overlay_write", decision.overlay_write},
          };
        }
        else
        {
          error_code = collab_err == "session not found" ? 404 : 400;
          invoke_error = collab_err.empty() ? std::optional<std::string>("collab env access failed")
                                            : std::optional<std::string>(collab_err);
        }
      }
      else if (capability_id == "builtin.collab.event.push")
      {
        integrations::CollabEvent event;
        std::string parse_err;
        if (!input.contains("event") || !ParseCollabEvent(input.at("event"), &event, &parse_err))
        {
          ok = false;
          error_code = 400;
          invoke_error = parse_err.empty() ? std::optional<std::string>("collab event invalid")
                                           : std::optional<std::string>(parse_err);
        }
        else
        {
          bool overlay_applied = false;
          integrations::CollabSessionState session;
          std::string collab_err;
          ok = integrations::PushCollabEvent(
              input.value("session_id", std::string()),
              event,
              input.value("source_role", std::string("guest")),
              deps.now_unix_ms ? deps.now_unix_ms() : 0,
              &overlay_applied,
              &session,
              &collab_err);
          if (ok)
          {
            result = nlohmann::json{
                {"session_id", session.session_id},
                {"overlay_applied", overlay_applied},
                {"session", integrations::SerializeCollabSessionState(session)},
            };
          }
          else
          {
            if (collab_err == "session not found")
            {
              error_code = 404;
            }
            else if (collab_err == "session not paired")
            {
              error_code = 409;
            }
            else if (collab_err == "site blocked by collab policy" ||
                     collab_err == "collab event rejected")
            {
              error_code = 403;
            }
            else
            {
              error_code = 400;
            }
            invoke_error = collab_err.empty() ? std::optional<std::string>("collab event push failed")
                                              : std::optional<std::string>(collab_err);
          }
        }
      }
      else if (descriptor.provider_kind == "plugin")
      {
        std::string invoke_cap_err;
        ok = integrations::ResolvePluginCapabilityInvocation(
            capability_id, input, &result, &invoke_cap_err);
        if (!ok)
        {
          error_code = 400;
          invoke_error = invoke_cap_err.empty() ? std::optional<std::string>("plugin capability invoke failed")
                                                : std::optional<std::string>(invoke_cap_err);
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
      nlohmann::json meta = nlohmann::json{
          {"source_method", "capability.invoke"},
          {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto command_envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          "capability.invoke",
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          nlohmann::json{{"capability_id", capability_id}},
          nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
          payload,
          std::move(meta),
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
    }

    void HandleCapabilityQueryInvoke(const std::string &capability_id,
                                     const nlohmann::json &params,
                                     CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                     IpcAsyncDeps async_deps,
                                     const CapabilityHandlerDeps &deps)
    {
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");

      if (capability_id == "builtin.event.stream.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
        const auto input = params.value("input", nlohmann::json::object());
        auto future = std::async(std::launch::async, [deps, input, descriptor_json, correlation_id, trace_id]()
                                 {
          EventStreamQueryDeps query_deps;
          query_deps.load_ui_settings = [deps]() {
            return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
          };
          const auto response = BuildEventStreamQueryResponse(input, query_deps);
          if (!response.ok)
          {
            return response;
          }
          nlohmann::json envelope_json;
          try
          {
            envelope_json = util::ParseJsonOrThrow(response.payload);
          }
          catch (...)
          {
            return ErrorResponse(500, "capability.query: invalid world events envelope");
          }
          const auto result_payload = envelope_json.contains("payload") && envelope_json.at("payload").is_object()
                                          ? envelope_json.at("payload")
                                          : nlohmann::json::object();
          nlohmann::json meta = nlohmann::json{
              {"source_method", "capability.query"},
              {"descriptor", descriptor_json},
          };
          if (trace_id && !trace_id->empty()) {
            meta["trace_id"] = *trace_id;
          }
          const auto capability_query_envelope = aw::engine::contracts::MakeEnvelope(
              "query",
              "capability.query",
              aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
              aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
              nlohmann::json{{"capability_id", "builtin.event.stream.query"}},
              nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.event.stream.query"}},
              nlohmann::json{
                  {"ok", true},
                  {"capability_id", "builtin.event.stream.query"},
                  {"input", input},
                  {"result", result_payload},
              },
              std::move(meta),
              correlation_id,
              std::nullopt,
              "qry");
          return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_query_envelope)); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
        return;
      }

      if (capability_id == "builtin.agent.state.query")
      {
        auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return;
        }
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
        const auto input = params.value("input", nlohmann::json::object());
        const auto requested_workspace_id = input.value("workspace_id", std::string());
        const bool requested_audit_read = input.value("audit_read", false);
        const bool has_requested_audit_read = input.contains("audit_read");
        auto future = worker->Post([deps,
                                    input,
                                    descriptor_json,
                                    requested_workspace_id,
                                    requested_audit_read,
                                    has_requested_audit_read,
                                    correlation_id,
                                    trace_id](aw::store::StoreApi &api)
                                   {
          AgentStateQueryDeps query_deps;
          query_deps.build_world_state_response = deps.build_world_state_response;
          query_deps.load_ui_settings = [deps]() {
            return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
          };
          query_deps.append_agent_audit = deps.append_agent_audit;
          auto response = BuildAgentStateQueryResponse(api,
                                                       requested_workspace_id,
                                                       has_requested_audit_read,
                                                       requested_audit_read,
                                                       query_deps);
          if (!response.ok)
          {
            return response;
          }

          nlohmann::json envelope_json;
          try
          {
            envelope_json = util::ParseJsonOrThrow(response.payload);
          }
          catch (...)
          {
            return ErrorResponse(500, "capability.query: invalid agent state envelope");
          }

          const auto result_payload = envelope_json.contains("payload") && envelope_json.at("payload").is_object()
                                          ? envelope_json.at("payload")
                                          : nlohmann::json::object();
          const auto result_meta = envelope_json.contains("meta") && envelope_json.at("meta").is_object()
                                       ? envelope_json.at("meta")
                                       : nlohmann::json::object();
          nlohmann::json meta = nlohmann::json{
              {"source_method", "capability.query"},
              {"descriptor", descriptor_json},
          };
          if (trace_id && !trace_id->empty()) {
            meta["trace_id"] = *trace_id;
          }
          const auto capability_query_envelope = aw::engine::contracts::MakeEnvelope(
              "query",
              "capability.query",
              aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
              aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
              nlohmann::json{{"capability_id", "builtin.agent.state.query"}},
              nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.state.query"}},
              nlohmann::json{
                  {"ok", true},
                  {"capability_id", "builtin.agent.state.query"},
                  {"input", input},
                  {"result", result_payload},
                  {"result_meta", result_meta},
              },
              std::move(meta),
              correlation_id,
              std::nullopt,
              "qry");
          return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_query_envelope)); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
        return;
      }

      if (capability_id == "builtin.ui.settings.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        UiSettingsQueryDeps query_deps;
        query_deps.load_ui_settings = deps.load_ui_settings;
        query_deps.write_ui_settings = deps.write_ui_settings;
        query_deps.normalize_render_backend = deps.normalize_render_backend;
        query_deps.is_valid_render_backend = deps.is_valid_render_backend;
        query_deps.build_storage_governance_json = deps.build_storage_governance_json;
        query_deps.get_effective_render_backend_from_command_line = deps.get_effective_render_backend_from_command_line;
        query_deps.dx12_runtime_present = deps.dx12_runtime_present;
        query_deps.get_recommended_render_backend = deps.get_recommended_render_backend;
        const auto response = BuildUiSettingsQueryResponse(query_deps);
        if (!response.ok)
        {
          callback->Failure(response.error_code, response.error.c_str());
          return;
        }
        nlohmann::json result_payload;
        try
        {
          result_payload = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          callback->Failure(500, "capability.query: invalid ui settings response");
          return;
        }
        SuccessEnvelope(callback,
                        "query",
                        "capability.query",
                        nlohmann::json{
                            {"ok", true},
                            {"capability_id", capability_id},
                            {"input", params.value("input", nlohmann::json::object())},
                            {"result", result_payload},
                        },
                        nlohmann::json{{"capability_id", capability_id}},
                        nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                        nlohmann::json{
                            {"source_method", "capability.query"},
                            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                        },
                        correlation_id,
                        std::nullopt,
                        "qry",
                        trace_id);
        return;
      }

      if (capability_id == "builtin.storage.governance.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        StorageGovernanceQueryDeps query_deps;
        query_deps.load_ui_settings = deps.load_ui_settings;
        query_deps.build_storage_usage_json = deps.build_storage_usage_json;
        const auto response = BuildStorageGovernanceQueryResponse(query_deps);
        if (!response.ok)
        {
          callback->Failure(response.error_code, response.error.c_str());
          return;
        }
        nlohmann::json result_payload;
        try
        {
          result_payload = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          callback->Failure(500, "capability.query: invalid storage governance response");
          return;
        }
        SuccessEnvelope(callback,
                        "query",
                        "capability.query",
                        nlohmann::json{
                            {"ok", true},
                            {"capability_id", capability_id},
                            {"input", params.value("input", nlohmann::json::object())},
                            {"result", result_payload},
                        },
                        nlohmann::json{{"capability_id", capability_id}},
                        nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                        nlohmann::json{
                            {"source_method", "capability.query"},
                            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                        },
                        correlation_id,
                        std::nullopt,
                        "qry",
                        trace_id);
        return;
      }

      if (capability_id == "builtin.plugin.registry.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        PluginRegistryQueryDeps query_deps;
        query_deps.load_ui_settings = deps.load_ui_settings;
        query_deps.write_ui_settings = deps.write_ui_settings;
        query_deps.ensure_plugin_settings_values = deps.ensure_plugin_settings_values;
        const auto response = BuildPluginRegistryQueryResponse(query_deps);
        if (!response.ok)
        {
          callback->Failure(response.error_code, response.error.c_str());
          return;
        }
        nlohmann::json result_payload;
        try
        {
          result_payload = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          callback->Failure(500, "capability.query: invalid plugin registry response");
          return;
        }
        if (result_payload.contains("plugins") && result_payload.at("plugins").is_array())
        {
          for (auto &plugin_row : result_payload["plugins"])
          {
            if (!plugin_row.is_object())
            {
              continue;
            }
            const auto plugin_id = plugin_row.value("plugin_id", std::string());
            if (plugin_id.empty())
            {
              continue;
            }
            nlohmann::json policy_summary = nlohmann::json{
                {"commands", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
                {"context_actions", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
                {"capabilities", nlohmann::json{{"visible_count", 0}, {"hidden_count", 0}}},
            };
            if (plugin_row.contains("commands") && plugin_row.at("commands").is_array())
            {
              nlohmann::json filtered = nlohmann::json::array();
              size_t hidden_count = 0;
              for (const auto &command_row : plugin_row.at("commands"))
              {
                if (!command_row.is_object())
                {
                  continue;
                }
                const auto command_id = command_row.value("command_id", std::string());
                integrations::CommandDescriptor descriptor_row;
                std::string descriptor_err;
                if (!integrations::ResolvePluginCommandDescriptor(plugin_id, command_id, &descriptor_row, &descriptor_err))
                {
                  ++hidden_count;
                  continue;
                }
                aw::engine::policy::PolicyDecision decision;
                if (TryEvaluatePolicySubject(
                        aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                        params,
                        deps,
                        &decision,
                        &descriptor_err) &&
                    decision.allow)
                {
                  filtered.push_back(command_row);
                  continue;
                }
                ++hidden_count;
              }
              plugin_row["commands"] = filtered;
              policy_summary["commands"]["visible_count"] = filtered.size();
              policy_summary["commands"]["hidden_count"] = hidden_count;
            }
            if (plugin_row.contains("context_actions") && plugin_row.at("context_actions").is_array())
            {
              nlohmann::json filtered = nlohmann::json::array();
              size_t hidden_count = 0;
              for (const auto &action_row : plugin_row.at("context_actions"))
              {
                if (!action_row.is_object())
                {
                  continue;
                }
                const auto action_id = action_row.value("action_id", std::string());
                integrations::ContextActionDescriptor descriptor_row;
                std::string descriptor_err;
                if (!integrations::ResolvePluginContextActionDescriptor(plugin_id, action_id, &descriptor_row, &descriptor_err))
                {
                  ++hidden_count;
                  continue;
                }
                aw::engine::policy::PolicyDecision decision;
                if (TryEvaluatePolicySubject(
                        aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                        params,
                        deps,
                        &decision,
                        &descriptor_err) &&
                    decision.allow)
                {
                  filtered.push_back(action_row);
                  continue;
                }
                ++hidden_count;
              }
              plugin_row["context_actions"] = filtered;
              policy_summary["context_actions"]["visible_count"] = filtered.size();
              policy_summary["context_actions"]["hidden_count"] = hidden_count;
            }
            if (plugin_row.contains("capabilities") && plugin_row.at("capabilities").is_array())
            {
              nlohmann::json filtered = nlohmann::json::array();
              size_t hidden_count = 0;
              for (const auto &capability_row : plugin_row.at("capabilities"))
              {
                if (!capability_row.is_object())
                {
                  continue;
                }
                const auto plugin_capability_id =
                    capability_row.value("capability_id", std::string());
                if (plugin_capability_id.empty())
                {
                  ++hidden_count;
                  continue;
                }
                aw::engine::runtime::CapabilityRegistry capability_registry;
                aw::engine::contracts::CapabilityDescriptor descriptor_row;
                std::string descriptor_err;
                if (!ResolveCapabilityDescriptor(
                        plugin_capability_id,
                        &capability_registry,
                        &descriptor_row,
                        &descriptor_err) ||
                    descriptor_row.provider_kind != "plugin" ||
                    descriptor_row.provider_id != plugin_id)
                {
                  ++hidden_count;
                  continue;
                }
                aw::engine::policy::PolicyDecision decision;
                if (TryEvaluatePolicySubject(
                        aw::engine::policy::MakePolicySubjectDescriptor(descriptor_row),
                        params,
                        deps,
                        &decision,
                        &descriptor_err) &&
                    decision.allow)
                {
                  filtered.push_back(capability_row);
                  continue;
                }
                ++hidden_count;
              }
              plugin_row["capabilities"] = filtered;
              policy_summary["capabilities"]["visible_count"] = filtered.size();
              policy_summary["capabilities"]["hidden_count"] = hidden_count;
            }
            integrations::SettingsDescriptor settings_descriptor;
            std::string settings_err;
            if (integrations::ResolvePluginSettingsDescriptor(plugin_id, &settings_descriptor, &settings_err))
            {
              aw::engine::policy::PolicyDecision settings_decision;
              if (!TryEvaluatePolicySubject(
                      aw::engine::policy::MakePolicySubjectDescriptor(
                          settings_descriptor,
                          "settings_read",
                          "plugin"),
                      params,
                      deps,
                      &settings_decision,
                      &settings_err))
              {
                settings_decision.allow = false;
                settings_decision.denial_reasons.push_back(
                    settings_err.empty() ? "settings policy evaluation failed" : settings_err);
              }
              policy_summary["settings_read"] =
                  aw::engine::policy::PolicyDecisionToJson(settings_decision);
              if (!settings_decision.allow)
              {
                plugin_row["settings_values"] = nlohmann::json::object();
              }
            }
            plugin_row["policy_summary"] = std::move(policy_summary);
          }
        }
        SuccessEnvelope(callback,
                        "query",
                        "capability.query",
                        nlohmann::json{
                            {"ok", true},
                            {"capability_id", capability_id},
                            {"input", params.value("input", nlohmann::json::object())},
                            {"result", result_payload},
                        },
                        nlohmann::json{{"capability_id", capability_id}},
                        nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                        nlohmann::json{
                            {"source_method", "capability.query"},
                            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                        },
                        correlation_id,
                        std::nullopt,
                        "qry",
                        trace_id);
        return;
      }

      if (capability_id == "builtin.collab.peer.discover.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        SuccessEnvelope(callback,
                        "query",
                        "capability.query",
                        nlohmann::json{
                            {"ok", true},
                            {"capability_id", capability_id},
                            {"input", params.value("input", nlohmann::json::object())},
                            {"result", integrations::BuildCollabPeerDiscoveryPayload()},
                        },
                        nlohmann::json{{"capability_id", capability_id}},
                        nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                        nlohmann::json{
                            {"source_method", "capability.query"},
                            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                        },
                        correlation_id,
                        std::nullopt,
                        "qry",
                        trace_id);
        return;
      }

      if (capability_id == "builtin.collab.session.state.query")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return;
        }
        if (!EnforcePolicyDecision("capability.query", descriptor, params, deps, callback))
        {
          return;
        }
        const auto input = params.value("input", nlohmann::json::object());
        const auto session_id = input.value("session_id", std::string());
        nlohmann::json state_payload;
        std::string query_err;
        if (!integrations::BuildCollabSessionStatePayload(session_id, &state_payload, &query_err))
        {
          callback->Failure(query_err == "session not found" ? 404 : 400,
                            query_err.empty() ? "capability.query: collab session query failed"
                                              : query_err.c_str());
          return;
        }
        SuccessEnvelope(callback,
                        "query",
                        "capability.query",
                        nlohmann::json{
                            {"ok", true},
                            {"capability_id", capability_id},
                            {"input", input},
                            {"result", state_payload},
                        },
                        nlohmann::json{{"capability_id", capability_id}, {"session_id", session_id}},
                        nlohmann::json{{"entity_type", "collab_session"}, {"entity_id", session_id}},
                        nlohmann::json{
                            {"source_method", "capability.query"},
                            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                        },
                        correlation_id,
                        std::nullopt,
                        "qry",
                        trace_id);
        return;
      }

      callback->Failure(501, "capability.query not implemented for capability");
    }

  } // namespace

  bool HandleCapabilityQuery(const std::string &method,
                             const nlohmann::json &params,
                             CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                             IpcAsyncDeps async_deps,
                             const CapabilityHandlerDeps &deps)
  {
    if (method == "registry.listCapabilities")
    {
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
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
      size_t hidden_count = 0;
      for (const auto &descriptor : registry.List())
      {
        std::string decision_err;
        aw::engine::policy::PolicyDecision decision;
        if (!TryEvaluatePolicySubject(
                aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
                params,
                deps,
                &decision,
                &decision_err) ||
            !decision.allow)
        {
          ++hidden_count;
          continue;
        }
        resp["capabilities"].push_back(
            aw::engine::contracts::CapabilityDescriptorToJson(descriptor));
      }
      resp["visible_count"] = resp["capabilities"].size();
      resp["hidden_count"] = hidden_count;
      resp["policy_filtered"] = true;
      SuccessEnvelope(callback,
                      "query",
                      "registry.listCapabilities",
                      std::move(resp),
                      nlohmann::json::object(),
                      nlohmann::json{{"entity_type", "capability_registry"}, {"entity_id", "builtin"}},
                      nlohmann::json{{"source_method", "registry.listCapabilities"}},
                      correlation_id,
                      std::nullopt,
                      "qry",
                      trace_id);
      return true;
    }

    if (method == "registry.getCapability")
    {
      const auto correlation_id = OptionalString(params, "correlation_id");
      const auto trace_id = OptionalString(params, "trace_id");
      const auto capability_id = params.value("capability_id", "");
      if (capability_id.empty())
      {
        callback->Failure(400, "registry.getCapability: missing capability_id");
        return true;
      }
      aw::engine::runtime::CapabilityRegistry registry;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string resolve_err;
      if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
      {
        callback->Failure(404, resolve_err.c_str());
        return true;
      }
      if (!EnforcePolicyDecision("registry.getCapability", descriptor, params, deps, callback))
      {
        return true;
      }
      SuccessEnvelope(callback,
                      "query",
                      "registry.capability.get",
                      nlohmann::json{
                          {"ok", true},
                          {"capability", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
                      },
                      nlohmann::json{{"capability_id", capability_id}},
                      nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
                      nlohmann::json{{"source_method", "registry.getCapability"}},
                      correlation_id,
                      std::nullopt,
                      "qry",
                      trace_id);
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
      if (capability_id == "builtin.agent.action.apply")
      {
        auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto input = params.value("input", nlohmann::json::object());
        if (!input.contains("action") || !input.at("action").is_object())
        {
          callback->Failure(400, "capability.invoke: agent action input.action must be object");
          return true;
        }
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return true;
        }
        if (!EnforcePolicyDecision("capability.invoke", descriptor, params, deps, callback))
        {
          return true;
        }
        const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
        const auto action = input.at("action");
        const auto agent_id = input.value("agent_id", std::string("default-agent"));
        const auto correlation_id = OptionalString(params, "correlation_id");
        const auto trace_id = OptionalString(params, "trace_id");
        auto future = worker->Post([deps, input, action, agent_id, correlation_id, trace_id, descriptor_json](aw::store::StoreApi &api)
                                   {
          AgentActionCommandResult execution;
          std::string exec_err;
          AgentActionCommandDeps command_deps;
          command_deps.apply_world_action = deps.apply_world_action;
          command_deps.load_ui_settings = [deps]() {
            return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
          };
          command_deps.append_world_audit = deps.append_world_audit;
          command_deps.append_agent_audit = deps.append_agent_audit;
          command_deps.detach_deleted_pane = deps.detach_deleted_pane;
          if (!ExecuteAgentActionCommand(api,
                                         action,
                                         agent_id,
                                         command_deps,
                                         &execution,
                                         &exec_err,
                                         correlation_id))
          {
            return ErrorResponse(500, exec_err.empty() ? "agent action execution failed" : exec_err);
          }

          const auto capability_payload = nlohmann::json{
              {"ok", execution.ok},
              {"capability_id", std::string("builtin.agent.action.apply")},
              {"input", input},
              {"result", execution.response_payload},
              {"error_code", execution.ok ? nlohmann::json(nullptr)
                                           : nlohmann::json(execution.error_code.value_or(500))},
              {"error", execution.ok ? nlohmann::json(nullptr)
                                      : nlohmann::json(execution.error.value_or(std::string()))},
          };
          nlohmann::json meta = nlohmann::json{
              {"source_method", "capability.invoke"},
              {"descriptor", descriptor_json},
          };
          if (trace_id && !trace_id->empty()) {
            meta["trace_id"] = *trace_id;
          }
          const auto capability_command_envelope = aw::engine::contracts::MakeEnvelope(
              "command",
              "capability.invoke",
              aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
              aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
              nlohmann::json{{"capability_id", "builtin.agent.action.apply"}},
              nlohmann::json{{"entity_type", "capability"}, {"entity_id", "builtin.agent.action.apply"}},
              capability_payload,
              std::move(meta),
              execution.correlation_id,
              std::nullopt,
              "cmd");
          AppendCapabilityInvocationAudit("builtin.agent.action.apply",
                                          input,
                                          execution.response_payload,
                                          execution.ok,
                                          execution.error_code,
                                          execution.error,
                                          execution.correlation_id,
                                          capability_command_envelope.message_id);
          return OkResponse(aw::engine::contracts::EnvelopeToJson(capability_command_envelope)); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
        return true;
      }
      if (capability_id == "builtin.agent.actions.replay")
      {
        auto worker = deps.get_store_worker ? deps.get_store_worker() : nullptr;
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto input = params.value("input", nlohmann::json::object());
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return true;
        }
        if (!EnforcePolicyDecision("capability.invoke", descriptor, params, deps, callback))
        {
          return true;
        }
        const auto descriptor_json = aw::engine::contracts::CapabilityDescriptorToJson(descriptor);
        const auto correlation_id = OptionalString(params, "correlation_id");
        const auto trace_id = OptionalString(params, "trace_id");
        AgentReplayCommandDeps replay_deps;
        replay_deps.load_ui_settings = [deps]()
        { return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object(); };
        replay_deps.apply_world_action = deps.apply_world_action;
        auto future = worker->Post([input, descriptor_json, replay_deps, correlation_id, trace_id](aw::store::StoreApi &api)
                                   {
          return BuildAgentReplayCommandResponse(api, input, descriptor_json, replay_deps, correlation_id, trace_id); });
        StartAsyncResponse(callback, std::move(future), std::move(async_deps));
        return true;
      }
      if (capability_id == "builtin.agent.audit.configure")
      {
        const auto input = params.value("input", nlohmann::json::object());
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return true;
        }
        if (!EnforcePolicyDecision("capability.invoke", descriptor, params, deps, callback))
        {
          return true;
        }
        AgentAuditConfigureCommandDeps command_deps;
        command_deps.load_ui_settings = [deps]()
        { return deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object(); };
        command_deps.write_ui_settings = deps.write_ui_settings;
        const auto correlation_id = OptionalString(params, "correlation_id");
        const auto trace_id = OptionalString(params, "trace_id");
        const auto response = BuildAgentAuditConfigureCommandResponse(
            input,
            aw::engine::contracts::CapabilityDescriptorToJson(descriptor),
            command_deps,
            correlation_id,
            trace_id);
        if (!response.ok)
        {
          callback->Failure(response.error_code, response.error.c_str());
          return true;
        }
        callback->Success(response.payload);
        return true;
      }
      if (capability_id == "builtin.storage.gc.run")
      {
        aw::engine::runtime::CapabilityRegistry registry;
        aw::engine::contracts::CapabilityDescriptor descriptor;
        std::string resolve_err;
        if (!ResolveCapabilityDescriptor(capability_id, &registry, &descriptor, &resolve_err))
        {
          callback->Failure(404, resolve_err.c_str());
          return true;
        }
        if (!EnforcePolicyDecision("capability.invoke", descriptor, params, deps, callback))
        {
          return true;
        }
        StorageGcCommandDeps command_deps;
        command_deps.load_ui_settings = deps.load_ui_settings;
        command_deps.write_ui_settings = deps.write_ui_settings;
        command_deps.build_storage_usage_json = deps.build_storage_usage_json;
        const auto input = params.value("input", nlohmann::json::object());
        const auto correlation_id = OptionalString(params, "correlation_id");
        const auto trace_id = OptionalString(params, "trace_id");
        const auto response = BuildStorageGcCommandResponse(input, command_deps);
        if (!response.ok)
        {
          callback->Failure(response.error_code, response.error.c_str());
          return true;
        }
        nlohmann::json result_payload;
        try
        {
          result_payload = util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          callback->Failure(500, "capability.invoke: invalid storage gc response");
          return true;
        }
        nlohmann::json meta = nlohmann::json{
            {"source_method", "capability.invoke"},
            {"descriptor", aw::engine::contracts::CapabilityDescriptorToJson(descriptor)},
        };
        if (trace_id && !trace_id->empty())
        {
          meta["trace_id"] = *trace_id;
        }
        const auto command_envelope = aw::engine::contracts::MakeEnvelope(
            "command",
            "capability.invoke",
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"capability_id", capability_id}},
            nlohmann::json{{"entity_type", "capability"}, {"entity_id", capability_id}},
            nlohmann::json{
                {"ok", true},
                {"capability_id", capability_id},
                {"input", input},
                {"result", result_payload},
            },
            std::move(meta),
            correlation_id,
            std::nullopt,
            "cmd");
        callback->Success(util::DumpCanonical(aw::engine::contracts::EnvelopeToJson(command_envelope)));
        return true;
      }
      HandleCapabilityInvoke(capability_id, params, callback, deps);
      return true;
    }

    if (method == "capability.query")
    {
      const auto capability_id = params.value("capability_id", "");
      if (capability_id.empty())
      {
        callback->Failure(400, "capability.query: missing capability_id");
        return true;
      }
      if (params.contains("input") && !params.at("input").is_object())
      {
        callback->Failure(400, "capability.query: input must be object");
        return true;
      }
      HandleCapabilityQueryInvoke(capability_id, params, callback, std::move(async_deps), deps);
      return true;
    }

    return false;
  }

} // namespace aw
