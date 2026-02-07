# Second Desktop v1 (Architecture)

This document tracks the implementation architecture for the Second Desktop v1 refactor.
It is intentionally versioned with code and migration behavior.

## Scope

Second Desktop v1 introduces:

- Unified node graph model for desktop entities
- Camera-based infinite desktop rendering
- URL-scheme based pane routing (`app://`, `plugin://`, `http(s)://`)
- Env isolation via CEF `RequestContext`
- Share container (`.integrishare`) and selective import
- Agent/audit/collab/storage governance pipelines

## Phase P1 Baseline

P1 establishes the data and contract foundation:

- New storage entities:
  - `desktop_nodes`
  - `folder_items`
  - `desktop_edges`
  - `desktop_node_legacy_map`
- One-way migration from legacy `tabs` + `panes` to unified node rows
- IPC vNext skeleton:
  - `vnext.getState`
  - `vnext.applyAction`
  - `vnext.subscribeEvents`
- Runner selfcheck:
  - `--node-migration-selfcheck`

Legacy APIs remain active in P1 (dual-stack period).

## Phase P12 Baseline

P12 extends the runtime with agent/audit/replay primitives:

- Agent IPC v1:
  - `agent.getState`
  - `agent.applyAction`
  - `agent.subscribeEvents`
  - `agent.replayActions`
  - `agent.configureAudit`
- Mandatory action audit logging (`kind: agent.action`)
- Cursor-based audit event polling from JSONL log
- Replay pipeline with node/edge id remapping for deterministic re-apply
- Runner selfcheck:
  - `--agent-audit-selfcheck`

## Phase P13 Baseline

P13 adds collaboration v1 foundations:

- Collaboration runtime module: `src/integrations/collab_runtime.{h,cc}`
- Host-authoritative collab session state (URL/scroll/link-click sync)
- 6-digit pairing code and LAN discovery surface
- Env permission overlay rules:
  - default `once+ro`
  - optional escalation `session/persist` and `rw` with host confirmation
  - read-only guest writes routed to overlay (`guest_overlay_urls`)
- Site policy controls (allowlist/denylist)
- Runner selfcheck:
  - `--collab-selfcheck`

## Phase P14 Baseline

P14 hardens settings/i18n plumbing for v1:

- UI settings schema versioning + migration:
  - canonical `settings_schema_version`
  - canonical `locale` (legacy `language` migrated)
- Native settings normalization module:
  - `src/integrations/ui_settings_schema.{h,cc}`
- i18n pipeline bootstrap (v1 en-US only) shared by core UI + plugin pane fallbacks
- `app://settings` and Settings/About UI expose locale + restart-required semantics

## Data Model Summary

`desktop_nodes` is the main entity. Each row contains both content and geometry state:

- identity: `node_id`, `workspace_id`, `node_type`
- content: `title`, `url`, `note`, `resume_state`, `offline_artifacts`, `last_scroll`
- geometry: `x/y/w/h`, `z_index`, `is_focused`
- lifecycle: `state` (`open|minimized|closed|...`)
- migration traceability: `source_tab_id`

`folder_items` persists folder-local ordering and placeholder snapshot references.

`desktop_edges` persists directional graph links between nodes.

`desktop_node_legacy_map` records migration mappings from legacy IDs.

## Migration Rules (P1)

Migration `009_unified_nodes` is idempotent and includes:

- `panes` -> `desktop_nodes` (`node_type='pane'`, preserving geometry)
- `tabs` without panes -> closed pane nodes (`node_id='tab_<tab_id>'`)
- legacy mapping rows for both `pane` and `tab`

The migration does not delete or rewrite legacy tables in P1.

## Contract Versioning

vNext responses include:

- `contract_version: "vnext-1"`
- `compat_mode: "dual-stack"` (during migration window)

This allows UI/plugin/agent clients to negotiate behavior without breaking old paths.
