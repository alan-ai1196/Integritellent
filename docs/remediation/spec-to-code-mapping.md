# Spec To Code Mapping

This file translates the active architecture and contract documents into concrete code obligations for the current repository state.

**Source of Truth Inputs**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

If this file conflicts with older remediation notes or review snapshots, the source-of-truth documents above win.

## Mapping Table

| Spec doc | Required constraint | Current conflict files | Mandatory code action |
| --- | --- | --- | --- |
| `docs/architecture/world-kernel-and-shell-architecture.md` | Shell consumes contracts and projections; shell must not become product truth | `apps/ui/src/App.tsx`, `src/app/cef/ipc_capability_handler.cc`, `src/app/cef/ipc_workspace_handler.cc`, `src/app/cef/ipc_snapshot_handler.cc` | Continue decomposing shell orchestration into hooks/services/components and keep shell handlers as contract consumers rather than semantic owners |
| `docs/architecture/workflow-graph-domain-model.md` | Node / Interface / Edge / Capability / Policy / Run / Artifact / AuditRecord remain the domain core | `apps/ui/src/App.tsx`, `src/app/cef/ipc_workspace_handler.cc`, `src/store/store_api.cc` | Keep tab/pane as shell projection only, prevent reintroduction of runtime-facing legacy tab/pane models, and keep workspace/page editing routed through `node.*` commands |
| `docs/contracts/command-query-event-envelope.md` | One command/query/event transport with shared envelope metadata | `apps/ui/src/lib/nativeBridge.ts`, `src/app/cef/ipc_desktop_graph_handler.cc`, `src/app/cef/ipc_workspace_handler.cc`, `src/app/cef/ipc_snapshot_handler.cc` | Finish reducing ad hoc handler shaping and continue moving UI access through typed helper modules |
| `docs/contracts/capability-plane.md` | Capability discovery, invocation, policy, and reporting use shared descriptor/policy/report contracts | `src/app/cef/ipc_capability_handler.cc`, `src/integrations/plugin_runtime.cc`, `src/integrations/agent_runtime.cc`, `src/integrations/collab_runtime.cc`, `apps/ui/src/routing/pluginRegistry.tsx` | Keep remaining capability glue thin, prevent raw manifest reads in handlers, and widen registry-driven coverage where new surfaces appear |
| `docs/architecture/plugin-runtime-and-manifest.md` | Plugin manifest is normalized into runtime descriptors before registry/policy/UI consumption | `src/integrations/plugin_runtime.cc`, `plugins/official/sample-plugin/manifest.json`, `apps/ui/src/routing/pluginRegistry.tsx` | Preserve the normalized-descriptor pipeline and avoid UI/runtime paths that read raw manifest semantics directly |

## Current Conflict Inventory By Area

### Native / CEF

- `src/app/cef/ipc_router.cc`
  - Still owns top-level method registration and dispatch ordering.
  - No longer owns the full product runtime, but remains a coordination shell that should keep shrinking.
- `src/app/cef/ipc_capability_handler.cc`
  - Now routes most heavy branches through extracted services.
  - Remaining work is about final dispatch glue, not rebuilding the old giant inline implementation.
- `src/app/cef/ipc_workspace_handler.cc`
  - Still exposes shell projection controls such as `shell.tabs.*` and `shell.panes.*`.
  - This is acceptable as shell scope, but the handler must not regain domain-truth ownership.
- `src/app/cef/ipc_snapshot_handler.cc`
  - Still owns shell snapshot entrypoints.
  - Contract cleanup is largely done; remaining work is structural decomposition rather than semantic redesign.

### UI / Shell

- `apps/ui/src/App.tsx`
  - No longer carries the old direct `nativeCall(...)` sprawl for migrated paths.
  - No longer owns plugin discovery state, share/template state, about/support state, workspace explorer state, or several settings panels inline.
  - Still owns the largest remaining Workbench orchestration cluster: pane lifecycle, live pane hosting, shell tab/pane projection, canvas interaction, dock orchestration, and workspace switching flow.
- `apps/ui/src/lib/nativeBridge.ts`
  - Still provides the low-level stringly bridge primitive.
  - This is acceptable only as a substrate under typed helper modules.
- `apps/ui/src/lib/desktopGraphState.ts`
  - Correctly derives graph state from `world.state.query`, but still represents shell-facing projections rather than shared runtime contract types.
- `apps/ui/src/components/WorkspaceSection.tsx`
  - Now renders the explicit workspace explorer surface.
  - `apps/ui/src/lib/workspaceSectionState.ts` now owns its state/effect/action lifecycle.

### Integrations / Runtime

- `src/integrations/plugin_runtime.cc`
  - Already normalizes plugin capabilities, commands, context actions, and settings descriptors.
  - Remaining risk is future drift if new plugin surfaces bypass normalization.
- `src/integrations/agent_runtime.cc`
  - Capability-plane alignment is much better than the earlier review snapshot, but runtime-specific coordination logic still exists outside a fully generated contract matrix.
- `src/integrations/collab_runtime.cc`
  - Core write/query surfaces are capability-backed now.
  - Remaining work is structural cleanup and continued event/policy tightening.

### CI / Runner

- `.github/workflows/e2e.yml`
  - Already enforces many typed helper and legacy-ban gates.
  - Still lacks a fully generated contract completeness matrix from the active runtime registries.
- `src/runner/main.cc`
  - Selfchecks are strong and now validate discovery/reporting/policy flows.
  - Remaining work is broader contract-matrix generation rather than hand-maintained per-surface coverage.
- `scripts/check_no_legacy_api.ps1`
  - Now bans many bypass paths.
  - Should keep expanding where new helper families or handler bypass patterns appear.

## Current Wins That Replace Older Conflict Notes

The following older remediation statements are now outdated and should not be copied forward:

- `App.tsx` still carries broad direct method-string sprawl for migrated paths
- plugin and capability discovery use parallel reporting contracts
- handlers still read raw plugin manifest structures directly
- legacy runtime-facing `TabRow` / `PaneRow` models remain active runtime truth
- plugin/collab/agent capability paths are still mostly ad hoc

Those statements described earlier audit snapshots, not the current branch.

## Immediate Next Code Moves

1. Continue decomposing the Workbench shell from `apps/ui/src/App.tsx` into dedicated state hooks and render sections.
2. Continue shrinking `src/app/cef/ipc_capability_handler.cc` so it remains a dispatch shell over extracted services.
3. Translate or retire historical mixed-language review documents that still describe pre-refactor behavior as if it were current truth.
4. Expand CI and runner checks from explicit surface lists toward more registry-driven completeness validation.
