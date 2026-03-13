# Integritellent Remediation Plan

This plan converts the architecture audit in `docs/reviews/cef-react-architecture-audit.md` into an execution program.

## Audit conclusions being executed

The audit identified five structural problems that must be treated as active remediation work rather than deferred cleanup:

1. Legacy `desktop.*` tab/pane write APIs still exist in runtime paths.
2. `vnext graph` is not yet the only runtime truth model.
3. `src/app/cef/ipc_router.cc` remains a multi-domain control center.
4. `apps/ui/src/App.tsx` still mixes shell composition, orchestration, and domain state ownership.
5. Eventing, audit, plugin, agent, collab, storage, and env enforcement are not yet fully unified behind one capability plane.

## 90-day priority order

### P0 — immediate stop-growth work

- Freeze legacy `desktop.*` write paths.
- Treat `vnext.applyAction(...)` as the only allowed write entry for desktop graph truth.
- Add remediation state tracking and CI scaffolding.
- Add workflow concurrency and remediation observability.
- Inventory all runtime legacy callers before changing behavior.

### P1 — structural consolidation

- Replace dual-stack write flows with vnext-only write flows.
- Introduce a unified command/query/event envelope with correlation IDs.
- Replace `vnext.subscribeEvents` poll stub with a real event stream.
- Split `ipc_router.cc` into capability handlers.
- Split `App.tsx` into shell, orchestration, and surface modules.

### P2 — enforcement and cleanup

- Route plugin, agent, collab, audit, env, and storage through one capability plane.
- Enforce env/storage/audit/plugin policies by default, not just by settings presence.
- Unify share/snapshot/replay/import-export policy around vnext truth.
- Delete runtime legacy DTO usage, runtime legacy symbols, and obsolete docs/gates.

## Single-source-of-truth targets

The following modules must become the only truth-bearing runtime surfaces:

- Desktop graph runtime writes: `vnext.applyAction(...)`
- Native graph state response: `vnext.getState`
- Event subscription: `vnext.subscribeEvents` using a real event stream
- Persistent desktop topology: `desktop_nodes`, `desktop_edges`, `folder_items`
- Native lifecycle ownership: `MainWindow` + `LiveBrowserManager` with explicit close lifecycle

The following are not allowed to remain as runtime truth sources:

- Legacy `desktop.createTab`, `desktop.createPane`, `desktop.updateTab`, `desktop.updatePane`, `desktop.delete*` write paths
- Legacy tab/pane DTOs as primary write-side truth
- Runtime dual-write or shadow-write adapters
- UI-local mirror state that can be derived from graph state or event streams

## Phase breakdown

### R0 — bootstrap remediation state and gates

Deliverables:
- local `state.md`
- remediation docs
- workflow concurrency
- god-file growth visibility
- CI/default command inventory

### R1 — freeze legacy write path

Deliverables:
- runtime inventory of all legacy callers
- inventory gate/report in CI
- progressive caller removal from UI/native/runner
- cutoff note for legacy compatibility termination

### R2 — unify contracts

Deliverables:
- command/query/event envelope
- correlation IDs
- event schema docs
- at least one fully migrated end-to-end chain

### R3 — split native capability routing

Deliverables:
- capability handlers for desktop graph, live panes, env, share/snapshot, governance, plugin, agent/audit, collab, workspace/settings
- reduced `ipc_router.cc`
- first extracted seam landed on settings/plugin/storage via a dedicated handler module so `ipc_router.cc` now delegates that capability family instead of inlining it
- completed routing split leaves `ipc_router.cc` with dispatch plus system glue only; capability entry points now resolve through dedicated handler modules under `src/app/cef/`

### R4 — split React shell

Deliverables:
- `App.tsx` reduced to composition root
- separate desktop shell, live pane orchestration, internal route surface, command dock surface, share/snapshot surface, workspace management surface, bridge side-effects layer

### R5 — capability plane unification

Deliverables:
- plugin/agent/collab/storage/audit all routed through one contract/policy/audit path

### R6 — default enforcement

Deliverables:
- env boundary gate
- storage governance enforcement selfcheck
- audit completeness checks
- plugin capability audit gate

### R7 — share/snapshot/replay/import-export unification

Deliverables:
- shared policy surface
- schema versioning rules
- round-trip gate

### R8 — remove legacy runtime residues

Deliverables:
- legacy symbol ban in CI
- legacy DTO/runtime path removal
- obsolete docs and scripts removed or rewritten with cutoff notes

## Current scan baseline

### Native / CEF

- `src/app/win/main_window.cc` already follows the right close direction: UI-thread routing, `TryCloseBrowser()`, `OnBrowserBeforeClose`, per-env `CefRequestContext` cache roots, and explicit browser ownership handoff to `LiveBrowserManager`.
- `src/app/live_browser_manager.cc` owns live pane attach/detach state; UI still sequences much of the pane lifecycle, but native `node.delete` now includes a defensive detach fallback for deleted pane nodes.
- `src/app/cef/ipc_router.cc` no longer owns capability dispatch for product domains. Those entry points now route through dedicated handler modules, while the router keeps registration, dispatch order, and a thin set of system-only methods (`ping`, build-info, request-exit, support bundle export, shell/file helpers, safe-mode override, log tailing).

### Store / DB

- `src/store/dtos.h` still exposes both legacy `TabRow` / `PaneRow` and vnext `DesktopNodeRow` / `DesktopEdgeRow` / `FolderItemRow`.
- `src/store/store_db.cc` uses WAL, foreign keys, and transaction-wrapped migrations, but migration 12 dropped `tabs`/`panes` tables while runtime code still calls tab/pane APIs, proving that the dual stack now lives above schema level.

### UI / state

- `apps/ui/src/App.tsx` now creates, updates, and deletes workbench topology through graph-backed node actions rather than legacy desktop CRUD writes.
- `loadWorkbenchState()` now composes `vnext.getState + live.getState` and projects tabs/panes/activeTab locally from graph nodes.
- Empty-workspace bootstrap, popup/new-tab flows, URL updates, pane layout persistence, delete flows, and external open-url flows have been drained off legacy desktop CRUD.

### Integrations

- Snapshot/share/agent/collab/storage capability endpoints already exist, but they are parallel IPC families rather than one contract plane.
- `agent.applyAction` already reuses `ApplyVnextAction`, which is a useful anchor for later unification.
- `vnext.subscribeEvents` now uses JSONL cursor polling over `actions.jsonl`, `vnext.applyAction` appends `vnext.action` audit events for graph mutation consumers, and runner/CI now exercise that path with a dedicated selfcheck.

### Runner / workflow

- `.github/workflows/e2e.yml` already runs a broad selfcheck suite and uploads failure artifacts, but lacks workflow concurrency and remediation-focused gates.
- `src/runner/main.cc` already has strong selfcheck scaffolding that can host the future invariants suite.

## Dependency map

### Change first

- `apps/ui/src/App.tsx`
- `src/app/cef/ipc_router.cc`
- `.github/workflows/e2e.yml`
- `scripts/check_no_legacy_api.ps1`
- remediation docs and future IPC contract docs

### Depends on contract decisions

- plugin / agent / collab / audit event routing
- runner invariants and round-trip selfchecks
- storage/env enforcement gates

### Avoid broad changes until write-path freeze lands

- widespread plugin runtime reshaping
- large snapshot/share contract rewrites
- broad runner selfcheck rewrites

## Context7 guidance applied to this plan

- React: avoid contradictory, redundant, or duplicated state; preserve/reset state intentionally using identity and keys.
- SQLite: keep explicit transaction discipline around schema evolution; WAL and foreign keys remain the baseline.
- GitHub Actions: use workflow-level concurrency and preserve failure artifacts for triage.
- CEF: keep host-window close flow anchored on `TryCloseBrowser()` and finish shutdown only after browser close callbacks complete.
