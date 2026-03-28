# Context Action Descriptor Schema

Status: Draft
Source of truth for code: `engine/contracts/context_action_descriptor.h`

## Required fields

- `action_id`
- `plugin_id`
- `surface`
- `title`
- `required_permissions`
- `audit_level`

## Recommended fields

- `description`
- `when`
- `required_context`
- `policy_tags`
- `command_ref`
- `capability_ref`
- `side_effect_profile`
- `storage_profile`
- `visibility_rules`
- `target_ref`
- `target_url`
- `source_manifest_ref`

## Notes

- Context actions are UI entry surfaces, not capability bodies.
- They must resolve to a command or capability and then re-enter policy checks at that lower layer.
