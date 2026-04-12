# Template Registry Entry

**Status**: Active draft  
**Source of Truth for code**:
- `engine/contracts/template_registry_entry.h`
- `engine/contracts/template_registry_entry.cc`

**Related docs**:
- `docs/contracts/template-release-manifest.md`
- `docs/contracts/structured-data-authority.md`
- `docs/SHARE_TEMPLATE.md`

This document defines the structured contract for a template registry/listing entry.

It exists so shell/template browsers can consume one stable machine-readable shape instead of:

- re-reading raw manifests differently in each shell
- scraping narrative side files
- inferring structured fields from file names

## 1. Purpose

A template registry entry is a structured projection of a template release manifest plus registry-local location fields.

It is meant for:

- template browsers
- shell surfaces
- diagnostics
- import/export pickers

It is not the same thing as the full release manifest and it is not the same thing as the long-lived asset manifest.

## 2. Required fields

- `id`
- `name`
- `tab_count`
- `pane_count`
- `template_kind`
- `template_promotion_state`
- `zip_path`
- `folder_path`
- `source`

## 3. Recommended fields

- `description`
- `source_asset_ref`
- `source_revision_ref`
- `source_workspace_ref`
- `narrative_refs`
- `included`
- `readme_path`
- `share_card_path`

## 4. Structured meaning

### 4.1 Identity

- `id`
  - registry-facing entry id
  - commonly derived from the zip stem or template identifier

### 4.2 Projection state

- `template_kind`
  - current canonical value: `template_release_projection`
- `template_promotion_state`
  - `none`
  - `candidate`
  - `published`
  - `deprecated`

### 4.3 Provenance refs

- `source_asset_ref`
- `source_revision_ref`
- `source_workspace_ref`

These allow shells to reason about provenance without loading the full template package first.

### 4.4 Narrative refs

- `narrative_refs`
- `readme_path`
- `share_card_path`

These are references to narrative material.
They are not substitutes for canonical machine fields.

### 4.5 Included content flags

`included` projects the machine-readable content disclosure fields:

- `urls`
- `scroll`
- `screenshot`
- `mhtml`

## 5. Relationship to other contracts

- `TemplateReleaseManifest`
  - owns the release manifest shape on disk
- `TemplateRegistryEntry`
  - owns the shell/browser/listing projection shape
- `AssetManifest`
  - owns the long-lived reusable asset metadata shape

These should stay distinct.
