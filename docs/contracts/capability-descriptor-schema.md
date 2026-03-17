# Capability Descriptor Schema

Status: Draft  
Source of truth for code: `engine/contracts/capability_descriptor.h`

## Required fields

- `capability_id`
- `provider_id`
- `provider_type`
- `name`

## Recommended fields

- `description`
- `category`
- `version`
- `input_schema_ref`
- `output_schema_ref`
- `side_effect_profile`
- `execution_modes`
- `required_permissions`
- `env_requirements`
- `audit_requirements`
- `policy_tags`
- `ui_hints`
- `documentation_ref`
- `examples_ref`
- `deprecation_status`

## Notes

- Plugin-provided capabilities must set `provider_type = "plugin"` and `provider_id = plugin_id`.
- `documentation_ref`, `input_schema_ref`, and `output_schema_ref` should resolve relative to the plugin manifest directory when used from plugin manifests.
- The capability registry currently combines builtin descriptors with plugin descriptors via `engine/runtime/capability_registry.cc`.
