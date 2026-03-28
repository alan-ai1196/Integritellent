# Discovery Report

**Source of Truth**: `engine/contracts/discovery_report.h`  
**Audience**: runtime, UI, diagnostics, selfcheck, registry implementers

## Summary

All registry discovery surfaces return the same top-level shape:

- `DiscoveryResult<T>`
  - `items: T[]`
  - `report: DiscoveryReport`

`DiscoveryReport` is a discovery explanation object.
It summarizes why items were returned or filtered.
It does not replace `PolicyDecision`, and it is not an audit record.

## DiscoveryReport

Required fields:

- `subject_kind`
- `total_count`
- `returned_count`
- `visible_count`
- `hidden_count`
- `policy_filtered_count`
- `compatibility_filtered_count`
- `provider_filtered_count`
- `scope_filtered_count`
- `env_filtered_count`
- `search_filtered_count`
- `deprecated_count`
- `disabled_count`
- `warnings`
- `summary_tags`
- `subject_specific`

Rules:

- `total_count` is the candidate set considered by the registry for the current discovery scope.
- `returned_count` is the final `items.length`.
- `visible_count` / `hidden_count` describe visibility-layer results.
- the `*_filtered_count` fields explain which gates removed candidates.
- `subject_specific` is the only extension point for capability/plugin/template-specific reporting.

## DiscoveryWarning

Each warning has:

- `code`
- `severity`
- `message`
- `count`
- `subject_refs`
- `hint`

Rules:

- warning codes must be unique within one discovery report.
- warnings are stable diagnostic/reporting objects, not runtime events.
- warnings may be consumed by UI, diagnostics, selfchecks, and CI.

## Subject-Specific Extensions

Capability discovery uses `subject_specific` for buckets and availability summaries such as:

- `execution_mode_buckets`
- `side_effect_buckets`
- `provider_kind_buckets`
- `audit_level_buckets`
- `missing_dependency_count`
- `unavailable_due_to_policy_count`
- `unavailable_due_to_storage_governance_count`

Plugin discovery uses `subject_specific` for aggregate plugin-surface counts and compatibility/dependency summaries such as:

- `capability_count_total`
- `command_count_total`
- `pane_count_total`
- `settings_schema_count_total`
- `context_action_count_total`
- `manifest_invalid_count`
- `permission_blocked_count`
- `dependency_missing_count`
- `shell_incompatible_count`
- `kernel_incompatible_count`

## Notes

- Capability registry and plugin registry must not invent parallel top-level reporting contracts.
- Other docs should reference this document instead of restating discovery-report structure in full.
