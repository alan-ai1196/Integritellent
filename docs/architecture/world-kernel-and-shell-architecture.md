# World Kernel and Shell Architecture

**Status**: Active draft
**Source of Truth**:
- `docs/philosophy/design-philosophy.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/architecture/build-graph-decoupling.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/structured-data-authority.md`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

**Audience**: Core maintainers, plugin authors, runtime implementers, future shell authors

If this document conflicts with older mixed-language drafts or historical audit notes, this document wins.

## 1. Purpose

Integritellent is not defined by the current CEF + React desktop shell.
It is defined by a world-kernel-first contract stack:

- world-state and world-action contracts
- command/query/event envelopes
- capability descriptors and policy decisions
- storage governance, audit, share, snapshot, and environment semantics
- plugin, agent, and collaboration runtime contracts

The current desktop application is the first official reference shell.
It is important, but it is not the product truth.

The official default development path is now:

- cross-platform
- Ninja-only
- no-shell by default
- shell lanes opt-in

In concrete repository terms, that means:

- default configure/build uses the `ninja-debug` / `ninja-release` preset family or the matching `scripts/configure.*` + `scripts/build.*` entry points
- default builds target `out/build-core`
- default validation runs `IntegritellentRunnerCore`
- shell-specific lanes such as CEF move to explicit opt-in build directories such as `out/build-cef`

## 2. Architectural Split

### 2.1 World Kernel

The world kernel owns product truth.
It defines:

- domain objects such as workspace, graph asset, template, node, edge, interface, capability, run, artifact, audit record, and policy
- authoritative state transitions
- command, query, and event shapes
- policy and governance rules
- storage classes and lifecycle rules
- share/snapshot/import/export semantics
- capability registration and discovery semantics

In the current repository, kernel-facing contracts and policy are represented primarily by:

- `engine/contracts/*`
- `engine/policy/*`
- `engine/runtime/*`
- `docs/contracts/*`
- `docs/architecture/workflow-graph-domain-model.md`

### 2.2 Shell

The shell owns interaction, rendering, and host integration.
It may:

- render the current world state
- manage pane layout, shell tabs, and shell focus
- host live browser surfaces and internal panes
- translate user input into explicit domain commands or capability invocations
- expose shell-only infrastructure commands such as file pickers or devtools toggles

It must not:

- redefine domain truth
- create parallel policy rules
- invent shell-only capability semantics
- create shell-specific discovery contracts when a shared registry contract exists
- persist hidden product truth that cannot be reconstructed from world/kernel/runtime inputs
- smuggle shell-specific delete semantics such as recycle-bin behavior into core storage governance

In the current repository, the reference shell is primarily:

- `apps/ui/src/*`
- `shells/cef-shell/*`
- `shells/headless-shell/*`
- `shells/swift-shell/*`

Current planned shell set is:

- `cef-shell`
  - current reference shell
  - explicit opt-in shell lane
- `headless-shell`
  - default validation shell
- `swift-shell`
  - active Apple-native opt-in shell bootstrap
  - built through SwiftPM plus an Apple-only opt-in build lane
- `web-shell` / `unity-shell`
  - future shells, still placeholder-only

### 2.3 Distro

A distro packages defaults on top of the kernel + shell split.
It may select:

- default plugins
- default templates
- default policies
- default shell routes and settings
- default environment/governance presets

A distro must not redefine kernel semantics.

## 3. Current Repository Mapping

### 3.1 Shared Contracts and Policy

The current refactor has already moved several core responsibilities out of shell-local ad hoc code:

- `CapabilityDescriptor` is the formal runtime carrier for builtin and plugin capability metadata.
- `PolicySubjectDescriptor` and `PolicyDecision` define the runtime policy input/result model.
- `DiscoveryResult<T>` / `DiscoveryReport` / `DiscoveryWarning` define the shared discovery reporting model.
- command/query/event helper modules in the UI now unwrap the shared envelope contracts instead of letting `App.tsx` shape payloads ad hoc.

The current source-of-truth files are:

- `engine/contracts/capability_descriptor.h`
- `engine/contracts/discovery_report.h`
- `engine/policy/policy_subject_descriptor.h`
- `engine/policy/policy_decision.h`
- `docs/contracts/capability-plane.md`
- `docs/contracts/discovery-report.md`
- `docs/contracts/command-query-event-envelope.md`

### 3.2 Native Shell Dispatch

The CEF layer is moving from a giant handler model to a service/discovery/invoke split.
Current notable extraction points include:

- `engine/app/capability_registry_query.cc`
- `engine/app/capability_registry_support.cc`
- `engine/app/plugin_registry_query.cc`
- `engine/app/plugin_registry_policy_projection.cc`
- `engine/app/policy_runtime_support.cc`
- `engine/runtime/log_event_sink.h`
- `engine/shell_api/task_runner.h`
- `engine/app/settings_update_capabilities.cc`
- `shells/cef-shell/plugin_invoke_capabilities.cc`
- `engine/app/collab_invoke_capabilities.cc`
- `engine/app/sync_capability_queries.cc`
- `shells/cef-shell/async_builtin_capability_queries.cc`
- `shells/cef-shell/async_builtin_capability_invokes.cc`
- `shells/cef-shell/agent_action_invoke_capability.cc`
- `shells/cef-shell/offline_cache_manager.cc`
- `shells/cef-shell/snapshotter.cc`

This means `ipc_capability_handler.cc` is now much closer to a dispatch shell than it was during the earlier audit phase.
It still coordinates routing, envelope bridging, and final glue, but it no longer owns every capability implementation inline.

### 3.3 React Shell Decomposition

`apps/ui/src/App.tsx` is still the main shell composition root, but it is no longer the single location for every cross-domain concern.
The current decomposition already includes:

- plugin registry state: `apps/ui/src/lib/pluginRegistryState.ts`
- plugin discovery view-model derivation: `apps/ui/src/lib/pluginRegistryViewModels.ts`
- plugin action resolution: `apps/ui/src/lib/pluginActionResolution.ts`
- about/support state: `apps/ui/src/lib/aboutSupportState.ts`
- share/template state: `apps/ui/src/lib/shareTemplatesState.ts`
- workspace data contracts: `apps/ui/src/lib/workspaceData.ts`
- workspace explorer state/effects/actions: `apps/ui/src/lib/workspaceSectionState.ts`
- shared operation polling: `apps/ui/src/lib/operationPolling.ts`
- extracted settings/workspace/template UI surfaces under `apps/ui/src/components/*`

The remaining large React shell concern is the Workbench/orchestration cluster:

- pane lifecycle
- live pane attach/detach/navigation
- shell tab/pane projection
- canvas dragging, docking, and focus orchestration
- environment binding for panes
- workbench bootstrap and workspace switching flow

That remaining cluster is shell orchestration, not product truth.
It should continue moving into dedicated hooks and sections.

## 4. Shell-Owned State vs Kernel-Owned Truth

### 4.1 Allowed Shell-Owned State

The shell may own transient, interaction-specific state such as:

- active settings tab
- dock query text and keyboard selection
- current drag target
- temporary pane header edits
- canvas camera and pan/zoom interaction state
- open/closed UI overlays and menus

This state is allowed because it is purely about current interaction, not product truth.

### 4.2 Forbidden Shell-Owned Truth

The shell must not become the hidden owner of:

- workspace graph truth
- capability permission rules
- descriptor normalization rules
- discovery reporting schema
- snapshot/share/schema semantics
- plugin policy enforcement logic

If a shell feature needs these semantics, it must consume them through the shared contracts or runtime services.

## 5. Command, Query, Event, and Capability Boundaries

The current repository intentionally uses two unification rules:

### 5.1 Semantic domains remain explicit

Commands and queries keep domain prefixes:

- `workspace.*`
- `snapshot.*`
- `node.*`
- `audit.*`
- `env.*`
- `share.*`
- `runtime.*`
- `shell.*`
- `system.*`
- `diagnostics.*`

This avoids flattening the product into vague generic entity commands.

### 5.2 Transport and policy are unified

Even though semantic domains remain explicit, execution paths converge through:

- command/query/event envelopes
- typed UI helper modules
- policy checks for capability-backed and plugin-backed surfaces
- shared discovery reporting
- shared audit and storage-governance hooks where applicable

The shell therefore keeps semantic clarity without reintroducing parallel transport or reporting contracts.

## 6. Multi-Shell Compatibility Rule

A future web shell, Unity shell, MR shell, or diagnostic shell must be able to consume the same kernel contracts.
That does not require identical interaction models.
It does require:

- the same world-state and world-action semantics
- the same capability descriptors and policy decisions
- the same discovery reporting contract
- the same snapshot/share/environment semantics
- the same command/query/event envelopes

A new shell may replace rendering and input.
It may not fork the product truth.

## 7. Current Refactor Status

The following statements are true as of the current repository state:

- capability discovery and plugin discovery share one `DiscoveryReport` contract
- plugin capabilities, commands, context actions, and settings normalize into runtime descriptors before policy evaluation
- capability invocation routes through shared `PolicyDecision`
- legacy `desktop.*` write paths are removed from active runtime flows
- UI helper modules now own most migrated command/query/capability client paths
- `App.tsx` is materially smaller than the original audit snapshot, but Workbench orchestration is still concentrated there
- `ipc_capability_handler.cc` is materially smaller than the original audit snapshot, but final dispatch glue still remains there
- the build graph now has a real no-CEF default lane and an opt-in CEF lane; remaining decoupling work is concentrated in optional shell cleanup
- `LiveBrowserManager` and generic JSON utilities no longer expose CEF types in their public headers
- most shell-free app support/query/service code now lives under `engine/app/*` instead of `src/app/*`
- a real headless shell now exists and is linked into the standalone core/headless lane
- the headless shell now also owns a concrete `ITaskRunner` implementation instead of validating only window/file/browser seams
- a standalone no-CEF runner now exists (`IntegritellentRunnerCore`) and CI now uses it as the default validation lane via `core-headless.yml`

## 8. Active Technical Debt

The main shell-side debt is now concentrated in a few places rather than spread everywhere:

- `apps/ui/src/App.tsx`
  - remaining Workbench orchestration cluster
- `shells/cef-shell/ipc_capability_handler.cc`
  - remaining dispatch glue and registration shell for extracted services
- `CMakeLists.txt`, `cmake/FindCEF.cmake`, `scripts/package.ps1`, `.github/workflows/e2e.yml`
  - optional shell lane cleanup and packaging/release wiring still concentrate CEF-specific ownership
- `shells/cef-shell/ipc_workspace_handler.cc`
  - shell projection commands still carry final shell-specific tab/pane controls
- `shells/cef-shell/ipc_snapshot_handler.cc`
  - shell snapshot route remains a dedicated shell handler even though its contract surface is much cleaner than before

That is a tractable problem set.
It is no longer the broad legacy sprawl documented in the older audit snapshot.

## 9. Migration Rules

When introducing new behavior:

1. decide whether the change is kernel truth, shell orchestration, or distro defaulting
2. if it is kernel truth, define it in contracts/runtime/policy first
3. if it is shell orchestration, keep it reconstructible from contract inputs
4. if it is discovery or capability related, reuse `DiscoveryReport`, `CapabilityDescriptor`, `PolicySubjectDescriptor`, and `PolicyDecision`
5. if documentation duplicates an active contract, the schema or contract document wins and the duplicate doc should be reduced to a pointer

## 10. Documentation Policy

This file is the architectural source of truth for the world-kernel vs shell split.

The following documents should reference it instead of re-explaining the same boundary in parallel prose:

- `docs/architecture/path-ownership.md`
- `docs/remediation/spec-to-code-mapping.md`
- `docs/remediation/refactor-roadmap.md`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

Historical review documents may remain for context, but they must be marked as historical snapshots and must not override this document.
