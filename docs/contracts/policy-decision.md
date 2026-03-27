# Policy Decision

Status: Draft

This document records the runtime-facing `PolicyDecision` contract used to evaluate capability invocation in local runtime.

## Inputs

`PolicyDecision` consumes:

- normalized `CapabilityDescriptor`
- runtime actor/context
- policy/governance state

It does not directly consume raw plugin manifests or ad-hoc handler switches.

## Decision Shape

A `PolicyDecision` result must include:

- `allow`
- `denial_reasons`
- `required_confirmations`
- `effective_permissions`
- `audit_mode`
- `storage_grant`
- `resolved_capability_refs`
- `policy_refs_used`

## Evaluation Order

1. Resolve actor
2. Resolve runtime context
3. Compute effective permissions
4. Enforce `required_permissions`
5. Enforce minimum audit obligation
6. Enforce audit sink viability
7. Enforce `storage_profile` and storage governance
8. Resolve `capability_refs` as dependency graph only
9. Return allow/deny
10. Emit policy-decision audit hook

## Semantics

- `required_permissions` is a hard allow gate.
- `audit_level` is the minimum audit obligation.
- `storage_profile` is a hard runtime gate for persistent writes.
- `capability_refs` is dependency metadata, not an authority grant.

## Minimum Storage Grant Fields

`storage_grant` must include:

- `allow`
- `allowed_classes`
- `persistence_mode`
- `quota_scope_hint`
- `gc_behavior`
