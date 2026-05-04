# Plugin Manifest Schema

Status: Draft  
Source of truth for code: `engine/contracts/plugin_manifest.h`

## File name

- Runtime discovery now expects `manifest.json`.

## Required top-level fields

- `manifest_version`
- `plugin_id`
- `name`
- `version`
- `display_name`
- `documentation.overview`
- `documentation.agent_usage`

## Structured sections

- `entrypoints`
- `commands`
- `panes`
- `settings`
- `context_actions`
- `capabilities`
- `permissions`
- `audit_profile`
- `storage_profile`
- `documentation`
- `compatibility`
- `dependencies`
- `deprecation`

## Validation rules currently enforced

- `plugin_id` must be lowercase and limited to `[a-z0-9.-]`.
- `settings.defaults` and `settings.ui_hints` must be objects.
- Capability descriptors embedded in the manifest must validate against the shared capability descriptor contract.
- Plugin capability descriptors must normalize to `provider_kind = "plugin"` and `provider_id = plugin_id`.
- `storage_profile` now uses:
  - `allowed_classes`
  - `persistence_mode`
  - `expected_side_effects`
  - `quota_scope_hint`
  - `gc_behavior`
- Required documentation and schema references must exist on disk relative to the manifest directory.

## Current runtime behavior

- `engine/integrations/plugin_runtime.cc` loads and validates manifests.
- `shells/cef-shell/ipc_capability_handler.cc` exposes validated manifests through `capability.query("builtin.plugin.registry.query")` and capability descriptors through `registry.listCapabilities`.
- both discovery surfaces now use the shared reporting contract defined in `docs/contracts/discovery-report.md`.
- `src/runner/main.cc` validates manifest and registry behavior through plugin and capability selfchecks.
