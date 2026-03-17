# Refactor Roadmap

This roadmap supersedes the earlier R-series remediation framing whenever it conflicts with the latest spec-doc batch introduced at `HEAD` commit `1f7756b`.

## Authority Set

The following files are the current source of truth for architecture direction:

- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/philosophy/design-philosophy.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/world-service-evolution.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

Older remediation notes, audit notes, and implementation-era documents may remain as historical references, but they do not override the authority set above.

## Non-Negotiable Rules

1. There is one runtime truth path.
2. No long-lived compatibility adapter remains in live runtime code.
3. No dual-write or shadow-write path remains after the owning phase lands.
4. Shell code consumes world-kernel contracts; it does not define domain truth.
5. Plugin, agent, collab, audit, and storage behaviors converge on one capability and envelope model.
6. Every architecture move must land with matching selfcheck or CI enforcement.

## Fixed Priority Order

This priority order is mandatory and should not be reordered:

1. `world-kernel` and `contracts` before shell cleanup.
2. unified command/query/event envelope before any new IPC family.
3. capability plane before parallel plugin/agent/collab integration paths.
4. plugin, agent, collab, audit, and storage must converge on one capability entry model.
5. CI and runner selfchecks must evolve in the same commit window as architecture changes.

## Current Conflict Summary

- `src/app/cef/ipc_router.cc` still exposes shell-owned method dispatch and duplicated contract shaping.
- `apps/ui/src/App.tsx` still owns too much orchestration and stores too much shell-local derived state.
- `src/integrations/plugin_runtime.{h,cc}` still models plugins as lightweight UI metadata, not manifest-governed capability providers.
- `src/integrations/agent_runtime.cc` and `src/integrations/collab_runtime.cc` still maintain parallel event/audit conventions.
- `src/store/dtos.h` still exports legacy `TabRow` and `PaneRow`.
- `src/app/cef/ipc_snapshot_handler.cc` and `src/app/cef/ipc_workspace_handler.cc` still expose `desktop.*` shell-era method names.
- `.github/workflows/e2e.yml` and `src/runner/main.cc` still gate the current remediation state, not the new spec contracts.

## Execution Phases

### NX0

- Confirm the authority-set docs from git history.
- Record the spec set and immediate conflicts in local `state.md`.
- Commit the detection step independently.

### NX1

- Create remediation docs that map spec constraints to concrete files and removal tasks.
- Mark old remediation framing as subordinate to the authority set.
- Hard-code the fixed priority order above.

### NX2

- Inventory shell-owned domain truth, legacy DTOs, ad-hoc IPC, parallel integration paths, and outdated docs.
- Write exact file-level conflicts into `spec-to-code-mapping.md`.
- Expand the legacy-removal checklist beyond `desktop.*` writes to include DTOs, manifests, and doc conflicts.

### NX3

- Land explicit module boundaries:
  - `/engine/world-kernel`
  - `/engine/contracts`
  - `/engine/policy`
  - `/engine/audit`
  - `/engine/runtime`
  - `/engine/storage`
  - `/engine/sync`
  - `/shells/cef-shell`
- Move shared contracts and domain descriptors out of shell-specific code.
- Make CMake and include paths recognize the new engine/shell layout.

### NX4

- Define one command/query/event envelope contract and shared helpers.
- Migrate event subscription, agent action, plugin invocation, and collab event surfaces to the shared envelope.
- Remove remaining ad-hoc contract shaping from shell handlers.

### NX5

- Add capability descriptors, registry, invocation context, and audit/policy hooks.
- Route builtin, plugin, agent, and workflow-visible capabilities through the same registry.
- Stop allowing private state mutation paths outside the capability plane.

### NX6

- Replace the lightweight plugin schema with a manifest contract that includes:
  - permissions
  - audit profile
  - storage profile
  - documentation refs
  - capabilities
  - commands
  - panes
  - settings schema
  - context actions
- Reject incomplete manifests in runtime and selfchecks.

### NX7

- Reduce `App.tsx` to shell composition.
- Move domain semantics to shared graph/world structures centered on:
  - Node
  - Interface
  - Edge
  - Capability
  - Policy
  - Run
  - Artifact
  - Audit
- Remove naming and DTO residue that still centers tabs/panes instead of world objects.

### NX8

- Prepare service-ready protocol boundaries for:
  - audit ingestion
  - event plane
  - registry metadata
  - policy decisions
  - interconnect metadata
- Keep local runtime strong for CEF/browser/env ownership; do not create empty abstraction layers.

## Required CI Evolution

Each architecture phase must extend the gates, not defer them:

- envelope contract schema gate
- legacy symbol ban
- plugin manifest validation
- capability registry selfcheck
- event stream selfcheck
- audit trace selfcheck
- share/snapshot schema gate
- world-kernel contract smoke check
- CEF/request-context/env regression checks

## Context7 Guidance Applied

- React: remove redundant state and derive shell view data from canonical graph/runtime inputs; preserve or reset state intentionally by identity, not by accidental tree shape.
- SQLite: keep WAL, foreign keys, and transaction/savepoint discipline for multi-step writes and migrations; compatibility cutoffs belong in explicit migration notes, not runtime fallback code.
- GitHub Actions: keep concurrency enabled, upload predictable failure artifacts, and make architecture gates mechanically enforceable instead of reviewer-memory based.

## Definition of Done for This Refactor Line

- engine/contracts/world-kernel boundaries exist in code, not only in docs.
- shell method sprawl stops growing and begins consuming shared contracts.
- plugin runtime uses manifest-governed descriptors.
- capability registry exists and is exercised by runtime and CI.
- legacy tab/pane truth carriers are removed from runtime-facing surfaces.
- CI blocks regressions against the new architecture direction.
