# Settings Descriptor Schema

Status: Draft
Source of truth for code: `engine/contracts/settings_descriptor.h`

## Required fields

- `settings_id`
- `plugin_id`
- `schema_version`
- `required_permissions_read`
- `required_permissions_write`
- `audit_level_read`
- `audit_level_write`
- `storage_profile`

## Recommended fields

- `fields`
- `defaults`
- `migration_rules`
- `scopes_supported`
- `sensitive_fields`
- `export_policy`
- `policy_tags`
- `ui_hints`
- `source_manifest_ref`

## Notes

- Settings read and settings write are separate policy subjects.
- Settings writes always pass through storage governance.
- Sensitive fields can require stronger audit/write policy than ordinary settings reads.
