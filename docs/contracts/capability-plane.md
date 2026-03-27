# Capability Plane

**Status**: Active draft
**Source of Truth**:
- `engine/contracts/capability_descriptor.h`
- `engine/policy/policy_subject_descriptor.h`
- `engine/policy/policy_decision.h`
- `engine/contracts/discovery_report.h`
- `docs/contracts/ipc-contract-vnext.md`

## Summary

The Capability Plane is the single contract layer for:

- capability description
- capability discovery
- capability invocation
- policy enforcement
- audit attachment
- runtime integration

It replaces older parallel patterns where plugin, agent, collab, storage, or shell surfaces each invented their own discovery or execution path.

If this document conflicts with older drafts or mixed-language notes, this document wins.

## Goals

- Represent builtin, plugin, agent, workflow, and external capabilities through one descriptor model.
- Make discovery policy-aware by default.
- Make invocation policy-checked and auditable by default.
- Keep runtime truth in normalized contracts and services, not in shell-local ad-hoc branches.
- Allow UI, diagnostics, templates, and agents to consume the same capability semantics.

## Non-Goals

- This document does not define final UI layout.
- This document does not define marketplace or billing behavior.
- This document does not define every runtime implementation detail.

## Core Contracts

The Capability Plane depends on the following contract set:

- `CapabilityDescriptor`
  Source of truth: `docs/contracts/capability-descriptor-schema.md`

- `PolicySubjectDescriptor`
  Source of truth: `docs/contracts/policy-subject-descriptor.md`

- `PolicyDecision`
  Source of truth: `docs/contracts/policy-decision.md`

- `DiscoveryResult<T>` / `DiscoveryReport` / `DiscoveryWarning`
  Source of truth: `docs/contracts/discovery-report.md`

- command/query/event envelopes
  Source of truth: `docs/contracts/command-query-event-envelope.md`

## Capability Registry

The registry is the indexing layer for capabilities.
It is not the executor.

The registry is responsible for:

- registering descriptors
- listing discoverable descriptors
- resolving a descriptor by id
- feeding UI, diagnostics, templates, and agents

The registry must not expose raw unfiltered descriptor sets.
`registry.listCapabilities` and `registry.getCapability` are discovery surfaces and must honor policy visibility for the current actor/context.

Capability discovery uses the shared discovery-report contract from `docs/contracts/discovery-report.md`.

## Invocation Rules

Every capability invocation must:

1. resolve a normalized descriptor
2. run `PolicyDecision`
3. satisfy audit requirements
4. satisfy storage governance when relevant
5. emit envelope-shaped results
6. emit audit hooks

Capabilities are not allowed to bypass policy or audit through shell-local private paths.

## Non-Capability Surfaces

Some runtime surfaces are not capability bodies:

- commands
- context actions
- settings

These normalize to their own descriptors first, then project into `PolicySubjectDescriptor`.
They do not get flattened into fake capabilities.

## Discovery Rules

Discovery is explanatory, not just enumerative.

- capability registry discovery uses `DiscoveryResult<CapabilityDescriptor>`
- plugin registry discovery uses `DiscoveryResult<PluginManifestMeta>`
- both share the same top-level report contract
- subject-specific extensions belong under `report.subject_specific`

Parallel reporting contracts are not allowed.

## Runtime Integration

The runtime may expose shell-only infrastructure commands and queries, but capability-plane semantics still apply wherever a capability is involved.

Capability Plane integration is currently active for:

- builtin capability registry discovery
- plugin capability discovery
- plugin command/context-action/settings surfaces
- agent capability surfaces
- collab capability surfaces
- governance and storage capability surfaces

## Documentation Policy

This file is intentionally short.
Detailed field definitions belong in the schema documents listed above.

Other docs should reference this document and the schema docs instead of copying capability-plane semantics into parallel drafts.
