# Policy Subject Descriptor

Status: Draft
Source of truth for code: `engine/policy/policy_subject_descriptor.h`

## Subject kinds

- `capability`
- `command`
- `context_action`
- `settings_read`
- `settings_write`

## Required fields

- `subject_kind`
- `subject_id`
- `provider_kind`
- `provider_id`
- `required_permissions`
- `audit_level`
- `storage_profile`

## Recommended fields

- `policy_tags`
- `side_effect_profile`
- `target_ref`
- `visibility_rules`
- `resolved_capability_ref`
- `scope_ref`

## Notes

- `PolicyDecision` consumes `PolicySubjectDescriptor`, not raw manifest input.
- If a command or context action resolves to a capability, both the surface subject and the resolved capability must pass policy.
