# Command Descriptor Schema

Status: Draft
Source of truth for code: `engine/contracts/command_descriptor.h`

## Required fields

- `command_id`
- `plugin_id`
- `title`
- `required_permissions`
- `audit_level`
- `command_kind`
- `target_ref`

## Recommended fields

- `description`
- `category`
- `args_schema_ref`
- `result_schema_ref`
- `run_mode`
- `policy_tags`
- `side_effect_profile`
- `storage_profile`
- `visibility_rules`
- `match_text`
- `source_manifest_ref`

## Notes

- `command_kind` is the command surface routing kind, not a capability kind.
- `target_ref` points to the routed target:
  - capability id
  - pane route
  - settings section
  - shell/system action id
- Commands are policy subjects, not capability bodies.
