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

## Safety Defaults

Default export posture:
- URL/content inclusion off unless explicitly enabled
- Sensitive session state excluded by default
- User-facing prompts required on conflict-sensitive imports
