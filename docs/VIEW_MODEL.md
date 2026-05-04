# View Model

**Status**: Supplemental model note  
**Source of Truth Inputs**:
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/contracts/structured-data-authority.md`

Views define how schema-backed workspace data is presented (table/timeline style surfaces).

This document describes one presentation/data-query layer.
It is not the source of truth for asset lifecycle, template promotion, or narrative authority rules.

Typical view fields:
- `view_id`
- `schema_id`
- `type`
- `columns`
- `filters`
- `sort`
- `page_size`

Pagination should remain deterministic (stable cursor ordering).

These views complement, but do not replace, the desktop node graph used by Second Desktop canvas rendering.
