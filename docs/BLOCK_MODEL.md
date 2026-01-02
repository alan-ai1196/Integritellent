# Block Model (Workspace DB)

## Blocks
- `id`: text primary key
- `type`: text (block kind)
- `parent_id`: nullable text
- `position`: integer ordering hint (child blocks)
- `created_at`: unix ms integer
- `updated_at`: unix ms integer

## Child ordering
- Order by `position` ASC, `created_at` ASC, `id` ASC.
- New children use sparse positions (1000, 2000, 3000...) to avoid churn.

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
