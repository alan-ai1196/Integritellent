#include "app/cef/sync_capability_queries.h"

#include "app/cef/capability_registry_support.h"
#include "app/cef/plugin_registry_query.h"
#include "app/cef/policy_runtime_support.h"
#include "app/cef/storage_governance_query.h"
#include "app/cef/ui_settings_query.h"
#include "integrations/collab_query_service.h"
#include "util/json.h"

namespace aw
{

  SyncCapabilityQueryResult TryHandleSyncCapabilityQuery(
      const std::string &capability_id,
      const nlohmann::json &params,
      const CapabilityHandlerDeps &deps)
  {
    SyncCapabilityQueryResult output;

    auto build_descriptor = [&](aw::engine::contracts::CapabilityDescriptor *descriptor,
                                std::string *error)
    {
      return ResolveCapabilityDescriptor(capability_id, descriptor, error);
    };

    auto enforce_policy = [&](const aw::engine::contracts::CapabilityDescriptor &descriptor,
                              std::string *error)
    {
      aw::engine::policy::PolicyDecision decision;
      if (!TryEvaluatePolicySubject(
              aw::engine::policy::MakePolicySubjectDescriptor(descriptor),
              params,
              deps,
              &decision,
              error))
      {
        return false;
      }
      if (!decision.allow)
      {
        if (error)
        {
          *error = decision.denial_reasons.empty() ? "policy denied"
                                                   : "policy denied: " + decision.denial_reasons.front();
        }
        return false;
      }
      return true;
    };

    if (capability_id == "builtin.ui.settings.query")
    {
      output.handled = true;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string err;
      if (!build_descriptor(&descriptor, &err))
      {
        output.response = ErrorResponse(404, err.empty() ? "capability not found" : err);
        return output;
      }
      if (!enforce_policy(descriptor, &err))
      {
        output.response = ErrorResponse(403, err.empty() ? "policy denied" : err);
        return output;
      }
      UiSettingsQueryDeps query_deps;
      query_deps.load_ui_settings = deps.load_ui_settings;
      query_deps.write_ui_settings = deps.write_ui_settings;
      query_deps.normalize_render_backend = deps.normalize_render_backend;
      query_deps.is_valid_render_backend = deps.is_valid_render_backend;
      query_deps.build_storage_governance_json = deps.build_storage_governance_json;
      query_deps.get_effective_render_backend_from_command_line =
          deps.get_effective_render_backend_from_command_line;
      query_deps.dx12_runtime_present = deps.dx12_runtime_present;
      query_deps.get_recommended_render_backend = deps.get_recommended_render_backend;
      output.response = BuildUiSettingsQueryResponse(query_deps);
      return output;
    }

    if (capability_id == "builtin.storage.governance.query")
    {
      output.handled = true;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string err;
      if (!build_descriptor(&descriptor, &err))
      {
        output.response = ErrorResponse(404, err.empty() ? "capability not found" : err);
        return output;
      }
      if (!enforce_policy(descriptor, &err))
      {
        output.response = ErrorResponse(403, err.empty() ? "policy denied" : err);
        return output;
      }
      StorageGovernanceQueryDeps query_deps;
      query_deps.load_ui_settings = deps.load_ui_settings;
      query_deps.build_storage_usage_json = deps.build_storage_usage_json;
      output.response = BuildStorageGovernanceQueryResponse(query_deps);
      return output;
    }

    if (capability_id == "builtin.plugin.registry.query")
    {
      output.handled = true;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string err;
      if (!build_descriptor(&descriptor, &err))
      {
        output.response = ErrorResponse(404, err.empty() ? "capability not found" : err);
        return output;
      }
      if (!enforce_policy(descriptor, &err))
      {
        output.response = ErrorResponse(403, err.empty() ? "policy denied" : err);
        return output;
      }
      PluginRegistryQueryDeps query_deps;
      query_deps.load_ui_settings = deps.load_ui_settings;
      query_deps.write_ui_settings = deps.write_ui_settings;
      query_deps.ensure_plugin_settings_values = deps.ensure_plugin_settings_values;
      output.response = BuildPluginRegistryDiscoveryResponse(params, query_deps, deps);
      return output;
    }

    if (capability_id == "builtin.collab.peer.discover.query")
    {
      output.handled = true;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string err;
      if (!build_descriptor(&descriptor, &err))
      {
        output.response = ErrorResponse(404, err.empty() ? "capability not found" : err);
        return output;
      }
      if (!enforce_policy(descriptor, &err))
      {
        output.response = ErrorResponse(403, err.empty() ? "policy denied" : err);
        return output;
      }
      output.response = OkResponse(integrations::BuildCollabPeerDiscoveryPayload());
      return output;
    }

    if (capability_id == "builtin.collab.session.state.query")
    {
      output.handled = true;
      aw::engine::contracts::CapabilityDescriptor descriptor;
      std::string err;
      if (!build_descriptor(&descriptor, &err))
      {
        output.response = ErrorResponse(404, err.empty() ? "capability not found" : err);
        return output;
      }
      if (!enforce_policy(descriptor, &err))
      {
        output.response = ErrorResponse(403, err.empty() ? "policy denied" : err);
        return output;
      }
      const auto input = params.value("input", nlohmann::json::object());
      const auto session_id = input.value("session_id", std::string());
      nlohmann::json payload;
      std::string query_err;
      if (!integrations::BuildCollabSessionStatePayload(session_id, &payload, &query_err))
      {
        output.response = ErrorResponse(
            query_err == "session not found" ? 404 : 400,
            query_err.empty() ? "capability.query: collab session query failed" : query_err);
        return output;
      }
      output.response = OkResponse(payload);
      return output;
    }

    return output;
  }

} // namespace aw
