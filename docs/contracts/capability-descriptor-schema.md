# Capability Descriptor Schema

Status: Draft  
Source of truth for code: `engine/contracts/capability_descriptor.h`

## Required fields

- `capability_id`
- `provider_kind`
- `provider_id`
- `display_name`
- `description`
- `required_permissions`
- `audit_level`
- `policy_tags`
- `capability_refs`
- `storage_profile`

## Recommended fields

- `category`
- `version`
- `input_schema_ref`
- `output_schema_ref`
- `side_effect_profile`
- `execution_modes`
- `env_requirements`
- `ui_hints`
- `documentation_ref`
- `examples_ref`
- `source_manifest_ref`
- `source_builtin_metadata_ref`
- `deprecation_status`

## Notes

- `audit_requirements` is no longer the primary runtime field; normalized descriptors now carry `audit_level`.
- Plugin-provided capabilities must normalize to `provider_kind = "plugin"` and `provider_id = plugin_id`.
- Builtin descriptors must carry a non-empty `source_builtin_metadata_ref`.
- `storage_profile` carries:
  - `allowed_classes`
  - `persistence_mode`
  - `expected_side_effects`
  - `quota_scope_hint`
  - `gc_behavior`
- `documentation_ref`, `input_schema_ref`, and `output_schema_ref` should resolve relative to the plugin manifest directory when used from plugin manifests.
- The capability registry currently combines builtin descriptors with plugin descriptors via `engine/runtime/capability_registry.cc`.
