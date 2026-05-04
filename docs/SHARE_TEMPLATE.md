# Share and Template Formats

## Overview

Integritellent uses two related export/import formats:

1. **Second Desktop share container** (`.integrishare`)
2. **Template share zip** (`.integritellent-template.zip`)

`.integrishare` is the primary typed container for workspace-level transfer.
Template zips are release/distribution projections used for onboarding and demos.

Source-of-truth semantic distinction:

- `Workspace` = current working surface
- `GraphAsset` = reusable evolving graph identity
- `Template` = promoted reusable release form of an asset revision

This document is about current transfer formats, not the full canonical asset model.

## `.integrishare` Container

Container requirements:
- Single zip file
- Root `manifest.json`
- Typed payload folders under `contents/<type>/...`

Minimum manifest fields:
- `schema_version`
- `created_at`
- `created_by`
- `contents[]`
- `hashes`

Import behavior:
- Detect available content types
- Allow selective import
- Handle workspace conflicts (overwrite or new copy)
- Handle environment conflicts with prompt + default create-new behavior

## Template Zip (`.integritellent-template.zip`)

Template zip contains:
- `manifest.json`
- `layout.json`
- optional offline assets
- side docs: `README_share.md`, `share_card.txt`

Current template layout keeps a legacy-compatible `tabs/panes` payload shape for compatibility with template tooling.
The runtime converts imported content into the unified desktop node model.

That means the current template zip is a transport/release projection, not the canonical asset metadata contract.

The current runtime export path writes a `.integritellent-template.zip` and places `README_share.md` and `share_card.txt` inside the zip root as part of that release projection.
The export directory beside the zip now also writes:

- `manifest.json`
- `layout.json`
- `README_share.md`
- `share_card.txt`

so the release projection can be inspected without unpacking the archive.

Current structured fields that should exist on template release projections:

- `template_kind`
  - currently `template_release_projection`
- `template_promotion_state`
  - current export default is `candidate`
- `source_workspace_ref`
- `source_asset_ref`
  - may be supplied by export callers when a real asset identity exists
  - otherwise may be `null`
- `source_revision_ref`
  - may be supplied by export callers when a real asset revision exists
  - otherwise may be `null`
- `narrative_refs`
- `readme_ref`
- `share_card_ref`

These fields are machine-readable manifest fields.
`README_share.md` and `share_card.txt` remain narrative layers, not the runtime authority for standardized fields.

The current export contract now allows callers to pass:

- `source_asset_ref`
- `source_revision_ref`
- `source_workspace_ref`
- `template_promotion_state`
- `target_user_template_library`
- isolated `appdata_dir` overrides on bridge-host callers that need deterministic local export/import/template-library smoke paths

without requiring a full asset runtime implementation first.

When `target_user_template_library` is enabled, the current runtime export path publishes into the user template library under `<appdata>/templates/...`, not the built-in template root.

The current template registry/listing path should also expose these structured fields directly so shells can consume machine metadata without parsing narrative side files.

## Safety Defaults

Default export posture:
- URL/content inclusion off unless explicitly enabled
- Sensitive session state excluded by default
- User-facing prompts required on conflict-sensitive imports
