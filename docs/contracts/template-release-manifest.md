# Template Release Manifest

**Status**: Active draft  
**Source of Truth for code**:
- `engine/contracts/template_release_manifest.h`
- `engine/contracts/template_release_manifest.cc`

**Related docs**:
- `docs/contracts/asset-manifest.md`
- `docs/contracts/structured-data-authority.md`
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/SHARE_TEMPLATE.md`

This document defines the structured contract for the current template release projection manifest.

It is intentionally narrower than `AssetManifest`.

## 1. Purpose

The template release manifest exists so the current template zip path can expose structured release metadata without pretending to be the full long-lived asset model.

It describes the release projection of a template package, including:

- release projection kind
- promotion state
- source refs
- included content flags
- narrative file refs

## 2. Relationship to AssetManifest

`AssetManifest` describes the long-lived reusable graph asset.

`TemplateReleaseManifest` describes a release/distribution projection of a template package.

That means:

- a template release manifest may reference an asset or revision
- it is not itself the canonical long-lived asset contract
- it should still expose structured machine-readable release metadata

## 3. Required fields

- `template_version`
- `template_kind`
- `name`
- `tab_count`
- `pane_count`
- `template_promotion_state`

## 4. Recommended fields

- `description`
- `workspace_name`
- `source_workspace_ref`
- `source_asset_ref`
- `source_revision_ref`
- `narrative_refs`
- `readme_ref`
- `share_card_ref`
- `included`

## 5. Structured meaning

### 5.1 `template_kind`

Current canonical value:

- `template_release_projection`

This exists so consumers know the manifest represents a release projection, not a generic graph asset or workspace blob.

### 5.2 `template_promotion_state`

Uses the shared promotion-state enum semantics:

- `none`
- `candidate`
- `published`
- `deprecated`

### 5.3 Source refs

- `source_workspace_ref`
- `source_asset_ref`
- `source_revision_ref`

These are structured provenance fields.
They replace naming-convention inference or narrative-only provenance.

### 5.4 Narrative refs

- `narrative_refs`
- `readme_ref`
- `share_card_ref`

These point to narrative files.
They do not make those files the source of truth for standardized fields.

### 5.5 Included flags

`included` remains the current machine-readable disclosure of what the package contains:

- `urls`
- `scroll`
- `screenshot`
- `mhtml`

## 6. Layering rule

This manifest belongs to the structured exchange layer.

It may carry references to narrative material.
It must not require narrative file parsing to recover:

- promotion state
- source refs
- package kind
- included content flags

## 7. Current repository use

Current uses include:

- template export/import
- template listing/registry surfaces
- share selfcheck validation

Future shell surfaces should consume these structured fields directly.
