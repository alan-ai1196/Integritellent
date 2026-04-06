#include "contracts/capability/builtin_capability_metadata.h"

namespace aw::engine::contracts
{
  namespace
  {

    CapabilityStorageProfile ReadOnlyStorageProfile()
    {
      return CapabilityStorageProfile{};
    }

    CapabilityStorageProfile SettingsStorageProfile()
    {
      CapabilityStorageProfile profile;
      profile.allowed_classes = {"settings_state"};
      profile.persistence_mode = PersistenceMode::kPersistent;
      profile.expected_side_effects = {"local_state_write"};
      profile.quota_scope_hint = QuotaScopeHint::kApp;
      profile.gc_behavior = GcBehavior::kProtected;
      return profile;
    }

    CapabilityStorageProfile SnapshotStorageProfile()
    {
      CapabilityStorageProfile profile;
      profile.allowed_classes = {"snapshots_workspace", "snapshots_pane"};
      profile.persistence_mode = PersistenceMode::kPersistent;
      profile.expected_side_effects = {"artifact_generation", "local_state_write"};
      profile.quota_scope_hint = QuotaScopeHint::kWorkspace;
      profile.gc_behavior = GcBehavior::kProtected;
      return profile;
    }

    CapabilityStorageProfile PluginStorageProfile()
    {
      CapabilityStorageProfile profile;
      profile.allowed_classes = {"plugin_storage"};
      profile.persistence_mode = PersistenceMode::kPersistent;
      profile.expected_side_effects = {"local_state_write"};
      profile.quota_scope_hint = QuotaScopeHint::kPlugin;
      profile.gc_behavior = GcBehavior::kProtected;
      return profile;
    }

    CapabilityStorageProfile CollabCacheProfile(PersistenceMode persistence_mode)
    {
      CapabilityStorageProfile profile;
      profile.allowed_classes = {"collab_cache"};
      profile.persistence_mode = persistence_mode;
      profile.expected_side_effects = {"local_state_write"};
      profile.quota_scope_hint = QuotaScopeHint::kApp;
      profile.gc_behavior = GcBehavior::kEligible;
      return profile;
    }

    CapabilityStorageProfile RuntimeCacheProfile(const std::vector<std::string> &allowed_classes,
                                                 PersistenceMode persistence_mode,
                                                 const std::vector<std::string> &expected_side_effects,
                                                 QuotaScopeHint quota_scope_hint,
                                                 GcBehavior gc_behavior)
    {
      CapabilityStorageProfile profile;
      profile.allowed_classes = allowed_classes;
      profile.persistence_mode = persistence_mode;
      profile.expected_side_effects = expected_side_effects;
      profile.quota_scope_hint = quota_scope_hint;
      profile.gc_behavior = gc_behavior;
      return profile;
    }

    BuiltinCapabilityMetadata MakeBuiltinMetadata(
        std::string capability_id,
        std::string display_name,
        std::string description,
        std::string category,
        std::string input_schema_ref,
        std::string output_schema_ref,
        std::vector<std::string> side_effect_profile,
        std::vector<std::string> execution_modes,
        std::vector<std::string> required_permissions,
        AuditLevel audit_level,
        std::vector<std::string> policy_tags,
        std::vector<std::string> capability_refs,
        CapabilityStorageProfile storage_profile,
        std::string documentation_ref,
        std::string examples_ref)
    {
      BuiltinCapabilityMetadata metadata;
      metadata.descriptor.capability_id = std::move(capability_id);
      metadata.descriptor.provider_kind = ProviderKind::kBuiltin;
      metadata.descriptor.provider_id = "integritellent.core";
      metadata.descriptor.display_name = std::move(display_name);
      metadata.descriptor.description = std::move(description);
      metadata.descriptor.category = std::move(category);
      metadata.descriptor.version = "1.0";
      metadata.descriptor.input_schema_ref = std::move(input_schema_ref);
      metadata.descriptor.output_schema_ref = std::move(output_schema_ref);
      metadata.descriptor.required_permissions = std::move(required_permissions);
      metadata.descriptor.audit_level = audit_level;
      metadata.descriptor.policy_tags = std::move(policy_tags);
      metadata.descriptor.capability_refs = std::move(capability_refs);
      metadata.descriptor.storage_profile = std::move(storage_profile);
      metadata.descriptor.side_effect_profile = std::move(side_effect_profile);
      metadata.descriptor.execution_modes = std::move(execution_modes);
      metadata.descriptor.env_requirements = {};
      metadata.descriptor.documentation_ref = std::move(documentation_ref);
      metadata.descriptor.examples_ref = std::move(examples_ref);
      metadata.descriptor.source_builtin_metadata_ref =
          "engine/contracts/capability/builtin_capability_metadata.cc#" + metadata.descriptor.capability_id;
      metadata.descriptor.deprecation_status = DeprecationStatus::kActive;
      return metadata;
    }

  } // namespace

  const std::vector<BuiltinCapabilityMetadata> &BuiltinCapabilityMetadataTable()
  {
    static const std::vector<BuiltinCapabilityMetadata> kTable = {
        MakeBuiltinMetadata(
            "builtin.workspace.query",
            "Workspace Query",
            "Read world/workspace state through the shared workspace query plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted", "automated"},
            {"read_world_state"},
            AuditLevel::kBasic,
            {"world-kernel"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/command-query-event-envelope.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.event.stream.query",
            "Query Event Stream",
            "Query the unified runtime event stream through the capability query plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted", "automated"},
            {"read_event_stream"},
            AuditLevel::kBasic,
            {"events", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.ui.settings.query",
            "Query UI Settings",
            "Read UI settings through the capability query plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted", "automated"},
            {"read_ui_settings"},
            AuditLevel::kBasic,
            {"settings", "ui", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.storage.governance.query",
            "Query Storage Governance",
            "Read storage governance state through the capability query plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted", "automated"},
            {"read_storage_governance"},
            AuditLevel::kBasic,
            {"storage", "governance", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.storage.gc.run",
            "Run Storage GC",
            "Execute storage governance GC through the capability plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"storage_write", "governance", "audit_sensitive"},
            {"manual", "assisted"},
            {"modify_storage_governance"},
            AuditLevel::kRequired,
            {"storage", "gc", "capability-plane"},
            {},
            SettingsStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.agent.actions.replay",
            "Replay Agent Actions",
            "Replay agent action history through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"workspace_write", "audit_sensitive"},
            {"assisted", "automated"},
            {"modify_workspace"},
            AuditLevel::kRequired,
            {"agent", "replay", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.agent.audit.configure",
            "Configure Agent Audit",
            "Configure agent audit settings through the capability plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"settings_write", "audit_sensitive"},
            {"manual", "assisted"},
            {"configure_agent_audit"},
            AuditLevel::kRequired,
            {"agent", "audit", "capability-plane"},
            {},
            SettingsStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.agent.state.query",
            "Query Agent State",
            "Query agent-visible world state through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only", "audit_optional"},
            {"assisted", "automated"},
            {"read_world_state"},
            AuditLevel::kBasic,
            {"agent", "world", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.agent.action.apply",
            "Apply Agent Action",
            "Apply agent-authored world actions through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"workspace_write", "agent_action", "audit_sensitive"},
            {"assisted", "automated"},
            {"modify_workspace"},
            AuditLevel::kRequired,
            {"agent", "world", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.peer.discover.query",
            "Discover Collab Peers",
            "List visible collab peers through the capability query plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted"},
            {"read_collab_state"},
            AuditLevel::kBasic,
            {"collab", "query", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.session.state.query",
            "Query Collab Session State",
            "Read a collab session state through the capability query plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted"},
            {"read_collab_state"},
            AuditLevel::kBasic,
            {"collab", "query", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.session.host.start",
            "Start Collab Session",
            "Start a collab session through the capability plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"collab_write", "audit_sensitive"},
            {"manual", "assisted"},
            {"start_collab_session"},
            AuditLevel::kRequired,
            {"collab", "capability-plane"},
            {},
            CollabCacheProfile(PersistenceMode::kSession),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.session.pair",
            "Pair Collab Session",
            "Pair to a collab session through the capability plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"collab_write", "audit_sensitive"},
            {"manual", "assisted"},
            {"join_collab_session"},
            AuditLevel::kRequired,
            {"collab", "capability-plane"},
            {},
            CollabCacheProfile(PersistenceMode::kSession),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.session.policy.set",
            "Set Collab Session Policies",
            "Update collab session site policies through the capability plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"collab_write", "policy_write", "audit_sensitive"},
            {"manual", "assisted"},
            {"modify_collab_policy"},
            AuditLevel::kRequired,
            {"collab", "policy", "capability-plane"},
            {},
            CollabCacheProfile(PersistenceMode::kPersistent),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.env.access.request",
            "Request Collab Env Access",
            "Request environment access within a collab session through the capability plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"collab_write", "env_policy", "audit_sensitive"},
            {"manual", "assisted"},
            {"request_env_access"},
            AuditLevel::kRequired,
            {"collab", "env", "capability-plane"},
            {},
            CollabCacheProfile(PersistenceMode::kSession),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.collab.event.push",
            "Push Collab Event",
            "Push a collab event through the capability plane.",
            "collaboration",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"collab_write", "audit_sensitive"},
            {"manual", "assisted"},
            {"push_collab_event"},
            AuditLevel::kRequired,
            {"collab", "event", "capability-plane"},
            {},
            CollabCacheProfile(PersistenceMode::kSession),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.ui.settings.update",
            "Update UI Settings",
            "Update application UI settings through the capability plane.",
            "governance",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"settings_write", "governance"},
            {"manual", "assisted", "automated"},
            {"modify_ui_settings"},
            AuditLevel::kFull,
            {"settings", "ui", "capability-plane"},
            {},
            SettingsStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.plugin.command.invoke",
            "Invoke Plugin Command",
            "Resolve and invoke manifest-governed plugin commands through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"capability_dispatch", "shell_navigation"},
            {"manual", "assisted"},
            {"invoke_plugin_command"},
            AuditLevel::kBasic,
            {"plugin", "command", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.plugin.context_action.invoke",
            "Invoke Plugin Context Action",
            "Resolve and invoke normalized plugin context actions through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"capability_dispatch", "shell_navigation"},
            {"manual", "assisted"},
            {"invoke_plugin_command"},
            AuditLevel::kBasic,
            {"plugin", "context-action", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.plugin.registry.query",
            "Query Plugin Registry",
            "Query manifest-governed plugin registry state through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            "docs/contracts/command-query-event-envelope.md#query-envelope",
            {"read_only"},
            {"manual", "assisted", "automated"},
            {"read_plugin_registry"},
            AuditLevel::kBasic,
            {"plugin", "registry", "capability-plane"},
            {},
            ReadOnlyStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.plugin.settings.update",
            "Update Plugin Settings",
            "Persist plugin settings through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"settings_write", "audit_sensitive"},
            {"manual", "assisted", "automated"},
            {"modify_plugin_settings"},
            AuditLevel::kRequired,
            {"plugin", "settings", "capability-plane"},
            {},
            PluginStorageProfile(),
            "docs/contracts/capability-plane.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.workspace.snapshot.create",
            "Create Workspace Snapshot",
            "Create a workspace snapshot through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"workspace_write", "artifact_generation", "audit_sensitive"},
            {"manual", "approval_required"},
            {"write_artifacts"},
            AuditLevel::kFull,
            {"snapshot", "capability-plane"},
            {},
            SnapshotStorageProfile(),
            "docs/contracts/command-query-event-envelope.md",
            "docs/remediation/spec-to-code-mapping.md"),
        MakeBuiltinMetadata(
            "builtin.workspace.snapshot.restore",
            "Restore Workspace Snapshot",
            "Restore a workspace snapshot through the capability plane.",
            "workspace_action",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            "docs/contracts/command-query-event-envelope.md#command-envelope",
            {"workspace_write", "audit_sensitive"},
            {"manual", "approval_required"},
            {"modify_workspace"},
            AuditLevel::kFull,
            {"snapshot", "capability-plane"},
            {},
            SnapshotStorageProfile(),
            "docs/contracts/command-query-event-envelope.md",
            "docs/remediation/spec-to-code-mapping.md"),
    };
    return kTable;
  }

} // namespace aw::engine::contracts
