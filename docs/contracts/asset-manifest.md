# Asset Manifest

**Status**: Active draft  
**Source of Truth for code**:
- `engine/contracts/asset_manifest.h`
- `engine/contracts/asset_manifest.cc`

**Related docs**:
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/contracts/structured-data-authority.md`
- `docs/contracts/command-query-event-envelope.md`

This document defines the structured manifest contract for long-lived graph assets.

It is not the same thing as:

- a workspace row
- a snapshot payload
- a share container manifest
- a template zip manifest

Those may reference or package an asset, but they are not automatically the asset truth.

## 1. Purpose

An asset manifest exists so the system can carry machine-readable information about a reusable graph asset:

- identity
- lifecycle
- lineage
- template promotion
- governance references
- run/audit references
- narrative references

## 2. Required fields

- `manifest_version`
- `asset_id`
- `asset_kind`
- `display_name`
- `lifecycle_state`
- `branch_id`
- `revision_id`
- `structure_ref`

## 3. Recommended fields

- `parent_revision_ids`
- `derived_from_asset_id`
- `workspace_ref`
- `template_ref`
- `template_promotion_state`
- `version_label`
- `capability_refs`
- `policy_refs`
- `run_refs`
- `audit_refs`
- `tags`
- `narrative_refs`
- `notes_ref`
- `documentation_ref`
- `metadata`
- `deprecation_status`

## 4. Structured meaning

### 4.1 Identity

- `asset_id`
  - stable long-lived asset identity
- `branch_id`
  - line of evolution for the asset
- `revision_id`
  - concrete revision identity

### 4.2 Lifecycle

- `lifecycle_state`
  - `draft`
  - `stable`
  - `published`
  - `deprecated`

Lifecycle state is not the same thing as branch name or semantic version string.

### 4.3 Promotion

- `template_promotion_state`
  - `none`
  - `candidate`
  - `published`
  - `deprecated`

This field exists so template status is explicit and structured instead of inferred from naming or Markdown.

### 4.4 Structure

- `structure_ref`
  - canonical reference to the graph structure payload or equivalent machine-owned projection

The manifest is not required to inline the entire graph body.
It may point to a canonical structured payload.

### 4.5 Governance and execution references

- `capability_refs`
- `policy_refs`
- `run_refs`
- `audit_refs`

These are structured references, not prose hints.

### 4.6 Narrative references

- `narrative_refs`
- `notes_ref`
- `documentation_ref`

These fields may point to Markdown or other narrative material.
They are references to narrative, not replacements for canonical standardized fields.

## 5. Layering rule

The manifest belongs to the machine-canonical and structured-exchange layers.

It may carry annotation and reference fields.
It must not require Markdown parsing in order to recover standardized runtime fields.

## 6. Relationship to template/share manifests

Current repo implication:

- `.integrishare` manifest is a transfer container manifest
- `.integritellent-template.zip` manifest is a release/distribution projection manifest
- `AssetManifest` is the long-lived reusable asset metadata contract

These formats may overlap, but they must not silently collapse into one ambiguous concept.

## 7. Example shape

```json
{
  "manifest_version": "1.0",
  "asset_id": "graph.asset.research-reading",
  "asset_kind": "graph",
  "display_name": "Research Reading Graph",
  "lifecycle_state": "stable",
  "branch_id": "main",
  "revision_id": "rev_2026_04_12_001",
  "parent_revision_ids": ["rev_2026_04_10_004"],
  "derived_from_asset_id": null,
  "workspace_ref": "workspace.current.research-reading",
  "structure_ref": "workspace_snapshot:rev_2026_04_12_001",
  "template_ref": "template.research-reading.v1",
  "template_promotion_state": "published",
  "version_label": "1.0.0",
  "capability_refs": ["builtin.workspace.query"],
  "policy_refs": ["policy.default.local-runtime"],
  "run_refs": ["run_123"],
  "audit_refs": ["audit:world.action:123"],
  "tags": ["research", "reading"],
  "narrative_refs": ["docs/assets/research-reading.md"],
  "notes_ref": "docs/assets/research-reading-notes.md",
  "documentation_ref": "docs/assets/research-reading.md",
  "metadata": {
    "governance_class": "workspace",
    "visibility": "local"
  },
  "deprecation_status": "active"
}
```

## 8. Validation posture

The manifest contract should:

- validate required identity/lifecycle fields strictly
- treat narrative references as optional references
- allow explicit forward-compatible metadata extension through structured objects
- keep unknown free-form semantics out of required machine fields
