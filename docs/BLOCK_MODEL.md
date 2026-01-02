# Block Model (Workspace DB)

## Blocks
- `id`: text primary key
- `type`: text (block kind)
- `parent_id`: nullable text
- `created_at`: unix ms integer
- `updated_at`: unix ms integer

## Properties
Properties are stored as rows in the `properties` table:

- `(block_id, key, value_type, value_json)`
- `value_json` stores canonical JSON text.

## Canonical JSON rules
- UTF-8
- Reject NaN/Infinity
- Object keys sorted lexicographically (recursively)
- Arrays preserve order
- Numbers encoded without trailing zeros where possible
- When `value_type=timestamp`, store unix ms integer in `value_json`

## System keys (reserved)
Keys prefixed with underscore:

- `_title`
- `_status`
- `_origin`
- `_url`
- `_started_at`
- `_ended_at`
- `_error`
- `_fingerprint`
- `_reason`
- `_patch_summary`
