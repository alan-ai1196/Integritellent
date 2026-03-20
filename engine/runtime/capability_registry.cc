#include "runtime/capability_registry.h"

namespace aw::engine::runtime
{

  bool CapabilityRegistry::Register(const contracts::CapabilityDescriptor &descriptor,
                                    std::string *error)
  {
    if (!contracts::ValidateCapabilityDescriptor(descriptor, error))
    {
      return false;
    }
    if (descriptors_.contains(descriptor.capability_id))
    {
      if (error)
      {
        *error = "duplicate capability_id: " + descriptor.capability_id;
      }
      return false;
    }
    descriptors_.emplace(descriptor.capability_id, descriptor);
    return true;
  }

  bool CapabilityRegistry::RegisterMany(
      const std::vector<contracts::CapabilityDescriptor> &descriptors,
      std::string *error)
  {
    for (const auto &descriptor : descriptors)
    {
      if (!Register(descriptor, error))
      {
        return false;
      }
    }
    return true;
  }

  std::optional<contracts::CapabilityDescriptor> CapabilityRegistry::Find(
      const std::string &capability_id) const
  {
    const auto it = descriptors_.find(capability_id);
    if (it == descriptors_.end())
    {
      return std::nullopt;
    }
    return it->second;
  }

  std::vector<contracts::CapabilityDescriptor> CapabilityRegistry::List() const
  {
    std::vector<contracts::CapabilityDescriptor> out;
    out.reserve(descriptors_.size());
    for (const auto &[_, descriptor] : descriptors_)
    {
      out.push_back(descriptor);
    }
    return out;
  }

  size_t CapabilityRegistry::size() const
  {
    return descriptors_.size();
  }

  std::vector<contracts::CapabilityDescriptor> BuiltinCapabilityDescriptors()
  {
    return {
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.workspace.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Workspace Query",
            .description = "Read world/workspace state through the shared workspace query plane.",
            .category = "workspace_action",
            .version = "1.0",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"read_world_state"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"world-kernel"},
            .documentation_ref = "docs/contracts/command-query-event-envelope.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.event.stream.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query Event Stream",
            .description = "Query the unified runtime event stream through the capability query plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"read_event_stream"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"events", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.ui.settings.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query UI Settings",
            .description = "Read UI settings through the capability query plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"read_ui_settings"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"settings", "ui", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.storage.governance.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query Storage Governance",
            .description = "Read storage governance state through the capability query plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"read_storage_governance"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"storage", "governance", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.storage.gc.run",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Run Storage GC",
            .description = "Execute storage governance GC through the capability plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"storage_write", "governance", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"modify_storage_governance"},
            .audit_requirements = {"required"},
            .policy_tags = {"storage", "gc", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.agent.actions.replay",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Replay Agent Actions",
            .description = "Replay agent action history through the capability plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"workspace_write", "audit_sensitive"},
            .execution_modes = {"assisted", "automated"},
            .required_permissions = {"modify_workspace"},
            .audit_requirements = {"required"},
            .policy_tags = {"agent", "replay", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.agent.audit.configure",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Configure Agent Audit",
            .description = "Configure agent audit settings through the capability plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"settings_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"configure_agent_audit"},
            .audit_requirements = {"required"},
            .policy_tags = {"agent", "audit", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.agent.state.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query Agent State",
            .description = "Query agent-visible world state through the capability plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only", "audit_optional"},
            .execution_modes = {"assisted", "automated"},
            .required_permissions = {"read_world_state"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"agent", "world", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.agent.action.apply",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Apply Agent Action",
            .description = "Apply agent-authored world actions through the capability plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"workspace_write", "agent_action", "audit_sensitive"},
            .execution_modes = {"assisted", "automated"},
            .required_permissions = {"modify_workspace"},
            .audit_requirements = {"required"},
            .policy_tags = {"agent", "world", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.peer.discover.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Discover Collab Peers",
            .description = "List visible collab peers through the capability query plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"read_collab_state"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"collab", "query", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.session.state.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query Collab Session State",
            .description = "Read a collab session state through the capability query plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"read_collab_state"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"collab", "query", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.session.host.start",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Start Collab Session",
            .description = "Start a collab session through the capability plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"collab_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"start_collab_session"},
            .audit_requirements = {"required"},
            .policy_tags = {"collab", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.session.pair",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Pair Collab Session",
            .description = "Pair to a collab session through the capability plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"collab_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"join_collab_session"},
            .audit_requirements = {"required"},
            .policy_tags = {"collab", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.session.policy.set",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Set Collab Session Policies",
            .description = "Update collab session site policies through the capability plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"collab_write", "policy_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"modify_collab_policy"},
            .audit_requirements = {"required"},
            .policy_tags = {"collab", "policy", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.env.access.request",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Request Collab Env Access",
            .description = "Request environment access within a collab session through the capability plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"collab_write", "env_policy", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"request_env_access"},
            .audit_requirements = {"required"},
            .policy_tags = {"collab", "env", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.collab.event.push",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Push Collab Event",
            .description = "Push a collab event through the capability plane.",
            .category = "collaboration",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"collab_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"push_collab_event"},
            .audit_requirements = {"required"},
            .policy_tags = {"collab", "event", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.ui.settings.update",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Update UI Settings",
            .description = "Update application UI settings through the capability plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"settings_write", "governance"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"modify_ui_settings"},
            .audit_requirements = {"required"},
            .policy_tags = {"settings", "ui", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.plugin.command.invoke",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Invoke Plugin Command",
            .description = "Resolve and invoke manifest-governed plugin commands through the capability plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"capability_dispatch", "shell_navigation"},
            .execution_modes = {"manual", "assisted"},
            .required_permissions = {"invoke_plugin_command"},
            .audit_requirements = {"required"},
            .policy_tags = {"plugin", "command", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.plugin.registry.query",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Query Plugin Registry",
            .description = "Query manifest-governed plugin registry state through the capability plane.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#query-envelope",
            .side_effect_profile = {"read_only"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"read_plugin_registry"},
            .audit_requirements = {"query_optional"},
            .policy_tags = {"plugin", "registry", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.plugin.settings.update",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Update Plugin Settings",
            .description = "Update manifest-governed plugin settings through the capability plane.",
            .category = "governance",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .side_effect_profile = {"settings_write", "audit_sensitive"},
            .execution_modes = {"manual", "assisted", "automated"},
            .required_permissions = {"modify_plugin_settings"},
            .audit_requirements = {"required"},
            .policy_tags = {"plugin", "settings", "capability-plane"},
            .documentation_ref = "docs/contracts/capability-plane.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.workspace.snapshot.create",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Create Workspace Snapshot",
            .description = "Create a governed workspace snapshot artifact.",
            .category = "artifact_generation",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#event-envelope",
            .side_effect_profile = {"workspace_write", "artifact_generation", "audit_sensitive"},
            .execution_modes = {"manual", "approval_required"},
            .required_permissions = {"write_artifacts"},
            .audit_requirements = {"required"},
            .policy_tags = {"snapshot", "storage"},
            .documentation_ref = "docs/contracts/command-query-event-envelope.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
        contracts::CapabilityDescriptor{
            .capability_id = "builtin.workspace.snapshot.restore",
            .provider_id = "integritellent.core",
            .provider_type = "core_builtin",
            .name = "Restore Workspace Snapshot",
            .description = "Restore a workspace from a governed snapshot artifact.",
            .category = "workspace_action",
            .version = "1.0",
            .input_schema_ref = "docs/contracts/command-query-event-envelope.md#command-envelope",
            .output_schema_ref = "docs/contracts/command-query-event-envelope.md#event-envelope",
            .side_effect_profile = {"workspace_write", "audit_sensitive"},
            .execution_modes = {"manual", "approval_required"},
            .required_permissions = {"modify_workspace"},
            .audit_requirements = {"required"},
            .policy_tags = {"snapshot", "storage"},
            .documentation_ref = "docs/contracts/command-query-event-envelope.md",
            .examples_ref = "docs/remediation/spec-to-code-mapping.md",
            .deprecation_status = "active",
        },
    };
  }

  bool BuildCapabilityRegistry(const std::vector<contracts::PluginManifest> &manifests,
                               CapabilityRegistry *out,
                               std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "capability registry output is null";
      }
      return false;
    }
    CapabilityRegistry registry;
    if (!registry.RegisterMany(BuiltinCapabilityDescriptors(), error))
    {
      return false;
    }
    for (const auto &manifest : manifests)
    {
      if (!registry.RegisterMany(manifest.capabilities, error))
      {
        return false;
      }
    }
    *out = std::move(registry);
    return true;
  }

} // namespace aw::engine::runtime
