# Plugin Runtime And Manifest

**Status**: Active draft
**Source of Truth**:
- `engine/contracts/plugin_manifest.h`
- `engine/contracts/command_descriptor.h`
- `engine/contracts/context_action_descriptor.h`
- `engine/contracts/settings_descriptor.h`
- `engine/contracts/capability_descriptor.h`
- `engine/integrations/plugin_runtime.cc`

## Summary

The plugin runtime is not a shell-only extension hook.
It is the normalization and registration layer that turns plugin manifests into runtime contracts.

If this document conflicts with older drafts or mixed-language notes, this document wins.

## Runtime Responsibilities

The plugin runtime is responsible for:

1. loading plugin manifests
2. validating schema and compatibility
3. normalizing plugin surfaces into runtime descriptors
4. registering those descriptors into runtime registries
5. exposing plugin discovery through policy-aware discovery surfaces
6. ensuring plugin surfaces enter policy, audit, and storage governance

The plugin runtime must not:

- read raw manifests at call time inside handlers
- invent shell-local parallel semantics
- bypass capability, policy, or discovery contracts

## Normalization Pipeline

The required pipeline is:

`raw manifest -> normalized descriptors -> PolicySubjectDescriptor / CapabilityDescriptor -> runtime services`

Normalized descriptors are:

- `CommandDescriptor`
- `ContextActionDescriptor`
- `SettingsDescriptor`
- `CapabilityDescriptor`

Policy consumers must use normalized descriptors, not raw manifest JSON.

## Surface Mapping

### Commands

Plugin commands normalize into `CommandDescriptor`.
They remain command surfaces, not fake capabilities.

If a command ultimately targets a capability, command policy passes first and capability policy passes second.

Source of truth:
- `docs/contracts/command-descriptor-schema.md`
- `docs/contracts/policy-subject-descriptor.md`

### Context Actions

Context actions normalize into `ContextActionDescriptor`.
They remain UI-entry surfaces, not capability bodies.

Context action execution must still pass downstream command or capability policy.

Source of truth:
- `docs/contracts/context-action-descriptor-schema.md`
- `docs/contracts/policy-subject-descriptor.md`

### Settings

Plugin settings normalize into `SettingsDescriptor`.
Settings read and write are separate policy subjects.

Settings are not disguised capability invocations.

Source of truth:
- `docs/contracts/settings-descriptor-schema.md`
- `docs/contracts/policy-subject-descriptor.md`
- `docs/contracts/policy-decision.md`

### Capabilities

Plugin capabilities normalize into `CapabilityDescriptor` and enter the shared capability registry.

Source of truth:
- `docs/contracts/capability-descriptor-schema.md`

## Discovery

Plugin discovery is exposed through `builtin.plugin.registry.query`.

Plugin discovery uses the same top-level contract as capability discovery:

- `DiscoveryResult<T>`
- `DiscoveryReport`
- `DiscoveryWarning`

Plugin-specific aggregates belong under `report.subject_specific`.
Per-row parallel reporting contracts are not allowed.

Source of truth:
- `docs/contracts/discovery-report.md`

## Policy, Audit, And Storage

Plugin runtime must preserve runtime policy semantics for:

- required permissions
- audit obligations
- storage profile constraints
- capability dependency references

These semantics are not documentation-only metadata.
They are runtime inputs.

Source of truth:
- `docs/contracts/policy-decision.md`
- `docs/contracts/capability-plane.md`

## Lifecycle

The runtime lifecycle is intentionally simple:

1. discover
2. validate
3. normalize
4. register
5. activate
6. upgrade/deactivate/uninstall when needed

Lifecycle hooks may evolve, but normalization and registration remain mandatory.

## Compatibility And Dependencies

Plugin manifests must carry compatibility and dependency information.
Runtime loading must reject invalid or incompatible manifests.

Missing dependencies, shell incompatibility, and similar discovery issues should surface through `DiscoveryReport`.

## Documentation Policy

This file is intentionally shorter than older drafts.
Detailed field-level rules belong in the schema docs.

When editing plugin runtime behavior:

- update the code contract first
- update the schema docs second
- keep this file as the architecture summary
- do not copy long field lists here if a schema doc already owns them
