# Spec To Code Mapping

This file translates the latest architecture/philosophy/contract docs into concrete code obligations.

## Mapping Table

| Spec doc | Required constraint | Current conflict files | Mandatory code action |
| --- | --- | --- | --- |
| `docs/architecture/world-kernel-and-shell-architecture.md` | Shell consumes world contracts; shell must not define product truth | `src/app/cef/ipc_router.cc`, `apps/ui/src/App.tsx`, `src/app/cef/ipc_workspace_handler.cc`, `src/app/cef/ipc_snapshot_handler.cc` | Move shared contracts/domain descriptors under `engine/*`, reduce shell handlers to contract consumers, and rename shell-era surfaces that still define domain semantics |
| `docs/philosophy/design-philosophy.md` | System centers on method externalization, auditable capability execution, and human/agent collaboration under shared rules | `apps/ui/src/App.tsx`, `src/integrations/agent_runtime.cc`, `src/integrations/collab_runtime.cc`, `src/integrations/plugin_runtime.cc` | Remove parallel behavior paths and make agent/plugin/collab actions visible through shared capability + audit contracts |
| `docs/architecture/workflow-graph-domain-model.md` | Node / Interface / Edge / Capability / Policy / Run / Artifact / AuditRecord are the domain core | `src/store/dtos.h`, `src/store/store_api.cc`, `apps/ui/src/App.tsx`, `src/app/cef/ipc_workspace_handler.cc` | Remove `TabRow` / `PaneRow` from runtime-facing DTO surfaces, align handler names and projections to world objects, and treat tab/pane as shell projection only |
| `docs/contracts/capability-plane.md` | Unified capability descriptors, registry, invocation, policy checks, and audit hooks | `src/integrations/plugin_runtime.h`, `src/integrations/plugin_runtime.cc`, `src/integrations/agent_runtime.cc`, `src/integrations/collab_runtime.cc`, `apps/ui/src/routing/pluginRegistry.tsx` | Add capability descriptor/registry contract, register builtin and plugin capabilities, and stop allowing direct private mutation paths |
| `docs/architecture/world-service-evolution.md` | Service-ready boundaries for event plane, registry, policy, and audit without turning local runtime into a fake backend | `src/app/cef/ipc_router.cc`, `src/integrations/log_indexer_service.cc`, `src/integrations/collab_runtime.cc`, `src/integrations/agent_runtime.cc` | Define shared envelope/event/registry boundaries that can later back a world service while keeping local browser/env ownership local |
| `docs/contracts/command-query-event-envelope.md` | One envelope for commands, queries, and events with correlation/causation/source/actor/context/target/meta fields | `src/app/cef/ipc_desktop_graph_handler.cc`, `src/app/cef/ipc_capability_handler.cc`, `src/app/cef/ipc_settings_plugin_storage_handler.cc`, `apps/ui/src/lib/nativeBridge.ts` | Add shared envelope types/helpers, replace duplicated `contract_version` payload shaping, and migrate method-string paths to named envelope messages |
| `docs/architecture/plugin-runtime-and-manifest.md` | Manifest is the plugin contract and must include permissions, audit, storage, docs, commands, panes, settings, and capabilities | `src/integrations/plugin_runtime.h`, `src/integrations/plugin_runtime.cc`, `plugins/official/sample-plugin/manifest.json`, `apps/ui/src/routing/pluginRegistry.tsx` | Replace current plugin schema and runtime structs with manifest-governed descriptors, validate them in runtime and CI, and expose capabilities to registry discovery |

## Current Conflict Inventory By Area

### Native / CEF

- `src/app/cef/ipc_router.cc`
  - Still acts as top-level shell coordinator for a large method-string space.
  - Still carries duplicated contract logic for graph/action state payloads, but pane snapshot read/write now updates `DesktopNodeRow` directly instead of tab shadow rows.
- `src/app/offline_cache_manager.cc`
  - Quick-resume/offline-cache persistence now updates pane nodes directly instead of writing through `GetTab` / `UpsertTabRow`.
- `src/app/cef/ipc_desktop_graph_handler.cc`
  - Still exposes `vnext.*` as shell-specific method names instead of a shared envelope surface.
  - Still serializes `contract_version` and `correlation_id` ad hoc.
- `src/app/cef/agent_event_query.cc`
  - Still emits a specialized `agent.events` query envelope instead of a single capability-plane subscription/event surface.
- `src/app/cef/world_event_query.cc`
  - Now carries world event polling through a capability-backed query path, but the runtime still keeps a separate world-vs-agent event stream split instead of one unified subscription surface.
- `src/app/cef/ipc_snapshot_handler.cc`
  - Still exposes `desktop.*` snapshot method names, preserving shell-era contracts.
- `src/app/cef/ipc_workspace_handler.cc`
  - Shell projection methods now use `shell.tabs.*` and `shell.panes.*`, which is better than `desktop.*` but still not a final world-kernel contract surface.
  - `workspace.copy` now clones desktop nodes/edges/folder items instead of legacy tab/pane rows.
  - Live shell tab/pane handlers now operate through desktop nodes and workspace prefs rather than `GetTab` / `ListTabs` / `ReorderPanes` / `FocusPane` runtime APIs.

### Store / DB

- `src/store/dtos.h`
  - Legacy `TabRow` and `PaneRow` carriers have been deleted; remaining store cleanup is now about keeping legacy mapping explicitly migration-scoped.
- `src/store/store_api.cc`
  - Legacy tab/pane CRUD helpers have been deleted.
  - Still keeps migration-era legacy mapping visible above a pure migration boundary via explicit mapping helpers.
- `src/store/migrations/012_drop_legacy_tab_pane_tables.sql`
  - Confirms the schema already cut over; runtime headers and APIs are behind the schema direction.

### UI / Shell

- `apps/ui/src/App.tsx`
  - Still carries direct native method strings for workspaces, snapshots, plugins, env, live panes, shell file actions, and desktop snapshot methods.
  - World graph query/action calls now route through `apps/ui/src/lib/worldContracts.ts`, but the rest of the shell still bypasses contract-specific helpers.
  - Still owns many derived shell projections that should be moved to dedicated hooks or derived from canonical graph/runtime inputs.
- `apps/ui/src/lib/nativeBridge.ts`
  - Still exposes stringly-typed `nativeCall(method, params)` rather than envelope-oriented client helpers.
- `apps/ui/src/lib/worldContracts.ts`
  - Now centralizes `world.state.query` and `world.action.apply`, and should be the only UI entry for those runtime surfaces.
- `apps/ui/src/lib/capabilityContracts.ts`
  - Now centralizes `capability.invoke`, `capability.query`, and `registry.*`, and should be the only UI entry for those runtime surfaces.
- `apps/ui/src/routing/pluginRegistry.tsx`
  - Still models plugin metadata as UI-facing panes/commands/settings only, with no capability contract.
- `apps/ui/src/lib/desktopGraphState.ts`
  - Correctly derives graph state from `world.state.query`, but still treats node data as shell-local shape instead of consuming shared contract types.

#### Direct method inventory still present in `apps/ui/src/App.tsx`

- replaced by `registry.listPlugins`
- replaced by `capability.invoke` for plugin settings updates
- replaced by `snapshot.pane.create`
- replaced by `snapshot.pane.list`
- replaced by `snapshot.pane.restore`
- replaced by `shell.panes.focus`
- replaced by `shell.tabs.reorder`
- replaced by `shell.tabs.setActive`
- workspace CRUD/query methods via direct strings instead of a typed envelope client
- env/live/share/template/native shell methods via direct strings instead of typed envelope client
- UI settings writes replaced by `capability.invoke`

### Integrations

- `src/integrations/plugin_runtime.{h,cc}`
  - Plugin manifest lacks permissions, audit profile, storage profile, documentation refs, compatibility metadata, and capabilities.
- `src/integrations/agent_runtime.cc`
  - Uses separate audit/event conventions and replay helpers outside a shared capability invocation model.
- `src/integrations/collab_runtime.cc`
  - Models collab events locally and pushes them through separate `collab.*` routes rather than a shared event plane contract.
- `src/app/cef/ipc_capability_handler.cc`
  - Now owns builtin command/query capabilities for plugin settings, plugin commands, UI settings, agent state/action, and collab write/query paths.

#### Parallel subscription and contract families still active

- `src/app/cef/ipc_capability_handler.cc`
  - Owns the remaining world/agent/collab capability entrypoints, but the runtime still has specialized world-vs-agent polling families instead of a single event subscription surface
- `src/app/cef/ipc_settings_plugin_storage_handler.cc`
  - plugin registry discovery remains in `registry.listPlugins`, while plugin settings writes now flow through `capability.invoke`
- `src/app/cef/ipc_snapshot_handler.cc`
  - legacy pane snapshot shell methods replaced by `snapshot.pane.*`

### CI / Runner

- `.github/workflows/e2e.yml`
  - Already has concurrency, UI world-contract tests, and a world-envelope bypass gate, but still lacks full envelope schema/capability/world-kernel gates.
- `src/runner/main.cc`
  - Selfchecks are strong, but capability-plane coverage still leans on specialized plugin/agent/collab checks rather than one generated contract matrix from the active registry.
- `scripts/check_no_legacy_api.ps1`
  - Now bans direct UI bypasses of `world.state.query` / `world.action.apply` and bans reintroducing `TabRow` / `PaneRow` plus the removed tab/pane store API surface, but still does not cover the broader ad-hoc IPC family inventory.

## Mandatory Deletions or Replacements

### Delete

- runtime-facing use of `TabRow` and `PaneRow`
- old lightweight sample plugin manifest
- shell-era snapshot method names under `desktop.*`
- duplicated contract shaping logic in handlers once shared helpers exist

### Replace

- stringly-typed plugin metadata with manifest schema + capability descriptors
- `nativeCall(method, params)` call sites on critical runtime paths with envelope-oriented client helpers
- `plugin.*`, `agent.*`, and `collab.*` parallel event surfaces with shared envelope/capability routing
- legacy symbol gate with broader contract-shape gate

### Keep only as one-time migration or cutoff note

- legacy id maps needed to import old workspaces
- historical docs that explain removed contracts
- schema migration notes tied to a specific cutoff

## Immediate Next Code Moves

1. Add `engine/contracts` envelope and capability contracts plus plugin manifest schema types.
2. Add `engine/runtime` capability registry scaffolding.
3. Move current plugin runtime parsing onto the new manifest contract.
4. Update UI bridge code to consume typed envelope/capability helpers instead of open method strings on migrated paths.
5. Expand CI and runner to validate the new contracts and ban the old ones.
