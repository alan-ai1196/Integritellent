# Legacy Removal Checklist

This checklist tracks all architecture residue that conflicts with the current authority-set docs. It is broader than the original `desktop.*` write-path cleanup.

## Runtime symbol and contract removals

- [x] `app.setUiSettings`
- [x] `desktop.createTab`
- [x] `desktop.createPane`
- [x] `desktop.updateTab`
- [x] `desktop.updatePane`
- [x] `desktop.deleteTab`
- [x] `desktop.deletePane`
- [x] `desktop.createPaneSnapshot`
- [x] `desktop.listPaneSnapshots`
- [x] `desktop.restorePaneSnapshot`
- [x] `desktop.getState` as the primary UI state load path
- [x] `desktop.listTabs`
- [x] `desktop.reorderTabs`
- [x] `desktop.setActiveTab`
- [x] `desktop.reorderPaneZ`
- [x] `desktop.focusPane`
- [x] ad-hoc `plugin.*`, `agent.*`, and `collab.*` method families after they are replaced by envelope + capability surfaces
- [x] `plugin.list`
  - [x] `registry.listPlugins`
  - [x] `app.getUiSettings`
  - [x] `storage.getGovernance`
  - [x] `storage.runGc`
  - [x] `workspace.freezeNow`
  - [x] `workspace.restoreSnapshot`
  - [x] `workspace.pinSnapshot`
  - [x] `workspace.deleteSnapshot`
  - [x] `workspace.reindexLogs`
  - [x] `share.exportTemplate`
  - [x] `share.importTemplate`
  - [x] `workspace.createChildBlock`
  - [x] `workspace.moveChildBlock`
  - [x] `workspace.updateBlock`
- [x] `workspace.deleteBlock`
- [x] `app.requestExit`
- [x] `diagnostics.exportSupportBundle`
- [x] `shell.pickFolder`
- [x] `shell.openFolder`
- [x] `filesystem.openPath`
- [x] `shell.tabs.list`
- [x] `shell.panes.reorderZ`
- [x] `openUrl`
- [x] `workspace.getLayoutState`
- [x] `setSafeModeOverride`
- [x] `templates.list`
- [x] `live.attach`
- [x] `live.setBounds`
- [x] `live.detach`
- [x] `live.navigate`
- [x] `live.back`
- [x] `live.forward`
- [x] `live.reload`
- [x] `live.stop`
- [x] `live.restoreScroll`
- [x] `offline.cacheNow`
- [x] `offline.cancel`
- [x] `ping`
- [x] `app.getBuildInfo`
- [x] `tailLogs`
- [x] `live.getState`
- [x] `getSnapshot`
- [x] `listInteractables`
  - [x] `plugin.getSettings`
- [x] `plugin.setSettings`
- [x] `plugin.settings.get`
- [x] `plugin.settings.set`
- [x] `vnext.getState`
- [x] `vnext.applyAction`
- [x] `vnext.subscribeEvents`
- [x] `agent.getState`
- [x] `agent.applyAction`
- [x] `agent.subscribeEvents`
- [x] `agent.state.query`
- [x] `agent.action.apply`
- [x] `agent.events.poll`
- [x] `world.events.poll`
- [x] `collab.hostStart`
- [x] `collab.lanDiscover`
- [x] `collab.pair`
- [x] `collab.getState`
- [x] `collab.setSitePolicies`
- [x] `collab.requestEnvAccess`
- [x] `collab.pushEvent`
- [ ] shell-owned `contract_version = "vnext-1"` shaping duplicated across handlers

## Store and DTO residue

- [x] `TabRow` in `src/store/dtos.h`
- [x] `PaneRow` in `src/store/dtos.h`
- [ ] legacy mapping exposure as a runtime-facing concept instead of migration-only plumbing
- [ ] workspace-copy logic that still clones tab/pane rows instead of world graph objects
- [ ] lack of first-class graph asset identity/lineage in canonical runtime storage

## Plugin and capability residue

- [x] lightweight `plugin.json` schema without permissions/audit/storage/documentation/capabilities
- [x] plugin runtime structs limited to commands/panes/settings metadata
- [x] UI plugin metadata types that do not expose manifest-governed capabilities
- [ ] private plugin settings/storage flows that are not tied to manifest and policy descriptors

## UI shell residue

- [ ] direct method-string `nativeCall(...)` sprawl in `apps/ui/src/App.tsx`
- [x] direct UI bypasses of `world.state.query` / `world.action.apply` outside `apps/ui/src/lib/worldContracts.ts`
- [ ] shell-local duplication of derived graph state that should be computed from canonical state inputs
- [ ] old tab/pane naming used as if it were domain truth rather than shell projection
- [ ] shell surfaces that would need Markdown parsing for standardized asset/template fields

## Docs to rewrite, cut off, or retire

- [ ] `docs/PLUGIN_SYSTEM.md`
- [ ] `docs/BLOCK_MODEL.md`
- [ ] `docs/VIEW_MODEL.md`
- [ ] `docs/SNAPSHOT_MODEL.md`
- [x] `docs/architecture/ipc_vnext.md`
- [ ] old docs that still imply template == any graph or Markdown == runtime authority
- [ ] old remediation text that assumes the R-series midpoint is the target architecture

## CI and selfcheck residue

- [x] legacy gate expanded to ban `TabRow` / `PaneRow` and removed tab/pane store API reintroduction in runtime targets
- [x] plugin manifest validation gate
- [x] capability registry selfcheck
- [ ] audit trace completeness selfcheck
- [ ] envelope schema gate
- [ ] world-kernel contract smoke test
- [ ] share/snapshot schema gate aligned to the new domain model

## Cutoff rules

1. No new runtime code may introduce shell-owned domain semantics.
2. No new IPC family may bypass the shared envelope contract.
3. Migration-only code may translate historical identifiers once, but may not remain on the live write/read path.
4. No double-write, shadow-write, or parallel contract path is allowed.
5. Historical documents may mention removed concepts only as cutoff notes.
6. `src/*` is retired as an active ownership root; new shell-specific or business/runtime code must not be reintroduced under retired `src/app/cef/*`, `src/app/win/*`, `src/app/main.cc`, `src/runner/main.cc`, `src/bridge/devtools_client.*`, or any new `src/*` runtime path.

## Allowed remnants after completion

- one-time migrations
- versioned cutoff notes
- historical design notes kept outside live runtime guidance

Everything else should be deleted or rewritten.
