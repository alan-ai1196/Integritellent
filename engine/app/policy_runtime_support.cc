#include "app/policy_runtime_support.h"

#include <optional>
#include <utility>
#include <vector>

#include "integrations/plugin_runtime.h"
#include "integrations/storage_governance.h"

namespace aw
{
  namespace
  {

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

  } // namespace

  bool BuildPolicyRuntimeContext(
      aw::engine::contracts::ProviderKind provider_kind,
      const std::string &provider_id,
      const nlohmann::json &params,
      const aw::engine::contracts::CapabilityStorageProfile &storage_profile,
      const CapabilityHandlerDeps &deps,
      aw::engine::policy::PolicyRuntimeContext *out,
      std::string *error)
  {
    if (error)
    {
      error->clear();
    }
    if (!out)
    {
      if (error)
      {
        *error = "policy runtime context output is null";
      }
      return false;
    }
    aw::engine::policy::PolicyRuntimeContext context;
    context.actor = params.value(
        "actor",
      provider_kind == aw::engine::contracts::ProviderKind::kPlugin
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
    if (provider_kind == aw::engine::contracts::ProviderKind::kPlugin)
    {
      std::vector<std::string> declared_permissions;
      std::string permission_err;
      if (!integrations::ResolvePluginDeclaredPermissions(provider_id, &declared_permissions, &permission_err))
      {
        if (error)
        {
          *error = permission_err.empty() ? "policy failed to resolve plugin permissions" : permission_err;
        }
        return false;
      }
      context.declared_permissions = declared_permissions;
      if (!context.actor_grants.has_value() &&
          context.actor == "local_plugin:" + provider_id)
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
          storage_profile.persistence_mode != aw::engine::contracts::PersistenceMode::kNone;
    }

    context.policy_refs_used = {"policy.default.local-runtime"};
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
    context.storage_degraded_mode = integrations::ShouldBlockNewPersistentAssets(
        integrations::ParseStorageQuotaConfig(settings));
    *out = std::move(context);
    return true;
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
    aw::engine::policy::PolicyRuntimeContext context;
    if (!BuildPolicyRuntimeContext(
            subject.provider_kind,
            subject.provider_id,
            params,
            subject.storage_profile,
            deps,
            &context,
            error))
    {
      return false;
    }
    *out = aw::engine::policy::EvaluatePolicyDecision(subject, context);
    return true;
  }

} // namespace aw
