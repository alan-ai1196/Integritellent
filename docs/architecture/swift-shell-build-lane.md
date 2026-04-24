# Swift Shell Build Lane

## Purpose

This document defines the repository-level build lane for `swift-shell`.

The lane exists to make the Apple-native shell real and buildable without changing the default build truth:

- default development remains `out/build-core`
- headless/core remains the default validation lane
- CEF remains an explicit Windows shell lane
- `swift-shell` is an explicit Apple-only opt-in lane

## Current rule

`swift-shell` is built through SwiftPM and surfaced into the repo build graph through an opt-in CMake target.

The current target graph is:

- `integri_swift_shell`
  - invokes `swift build --package-path shells/swift-shell`
- `IntegritellentSwiftShellBridgeHost`
  - shell-owned C++ bridge host executable for flat JSON query transport
  - built as a dependency of the Swift shell lane
- `integri_swift_shell_tests`
  - invokes `swift test --package-path shells/swift-shell`
  - only created when `BUILD_TESTING=ON`

This keeps the shell lane explicit without dragging Swift shell requirements into the default core build.

## Presets

The opt-in presets are:

- `ninja-debug-swift-shell`
- `ninja-release-swift-shell`
- `ninja-build-debug-swift-shell`
- `ninja-build-release-swift-shell`
- `ninja-workflow-debug-swift-shell`
- `ninja-workflow-release-swift-shell`

These presets are gated to Apple hosts only.

## Commands

Direct SwiftPM:

```bash
swift build --package-path shells/swift-shell
swift test --package-path shells/swift-shell
```

Repo-integrated lane:

```bash
cmake --preset ninja-release-swift-shell
cmake --build --preset ninja-build-release-swift-shell
```

Optional isolated runtime-root overrides for local shell bring-up:

```bash
export INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB=/tmp/integritellent-swift-shell/integritellent.db
export INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR=/tmp/integritellent-swift-shell/templates
export INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR=/tmp/integritellent-swift-shell/appdata
```

These overrides are shell-lane only. They let the subprocess bridge host use deterministic local workspace/template/appdata roots for development and smoke validation without changing default repository runtime paths.
When only `INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR` is supplied, the Swift shell transport derives the workspace DB path from `<appdata>/workspace/integritellent.db` so host-backed query/import/export flows stay on the same isolated runtime root.

PowerShell wrappers:

```powershell
./scripts/configure.ps1 -Preset ninja-release-swift-shell
./scripts/build.ps1 -Preset ninja-build-release-swift-shell
```

## Boundary rules

- The lane must remain opt-in.
- The lane must remain Apple-only.
- The lane must not alter default `ninja-release` semantics.
- The lane must not require CEF.
- The lane must not pull Swift shell state or semantics into `engine/*`.
- Node selection, edge selection, hover, camera, and panel visibility must remain shell-local interaction state under SwiftUI/AppKit shell view ownership rather than being projected into kernel truth.
- Bridge-backed selected-node and selected-edge commands may use that shell-local interaction state only to choose targets; the actual graph mutation must still go through the shared bridge host and `world.action.apply`.
- Duplicate-selected-node and duplicate-selected-edge are shell command affordances over the existing bridge-backed `node.create` / `edge.create` actions. Shell-local selection may choose the source descriptor, but the duplicate is still shared world state only after the bridge accepts and reports it.
- Bridge-backed node movement now follows that same rule: AppKit drag state chooses the target and intended position, but the actual move is still expressed as a shared bridge-backed world action rather than a shell-local canvas write.
- Swift shell may render explicit pending node-move positions for canvas continuity while a bridge-backed move is in flight, but those pending positions remain shell-local presentation state and are reconciled against the next queried workspace snapshot.
- Canvas-native Delete/Forward Delete may use shell-local node or edge selection only to choose the target; the delete itself must still route through `SwiftShellApp` and bridge-backed `world.action.apply`.
- Bridge-created or bridge-updated edge ids may update shell-local edge selection so immediate follow-up Inspector edits and Delete shortcuts target the shared edge reported by the bridge.
- Selected-edge inspection must stay a shell-owned read-only utility/detail presentation over queried shared graph descriptors. The shell may use shell-local edge selection to choose which edge is being inspected, but that inspected state must not become engine truth.
- When an edge is selected, the Inspector may show grouped edge metadata and recent edge activity, but that activity must still come from the existing shared bridge-event projection rather than a shell-private inspector event model.
- Detail-driven inspector edits may use shell-local draft fields for the selected node title or selected edge label, but the applied mutation must still route back through `SwiftShellApp` and the shared bridge-host `world.action.apply` path.
- Diagnostics must stay a shell-owned presentation layer over shared runtime-root, provider, capability, template, and bridge-activity projections, whether it is shown in the bounded bottom-panel deck or in the auxiliary Diagnostics `Window` scene.
- Diagnostics should make bridge completeness visible by surfacing transport mode, host-path resolution, host-derived support reporting, and preview fallback boundaries in the existing diagnostics surface/window rather than a new subsystem.
- The bottom-panel selector must stay a short mutually exclusive segmented-control set. The current five-surface utility deck remains within Apple-native segmented-control guidance because it is a bounded shell-local presentation choice, not a custom navigation system.
- Inspector and other utility/detail surfaces should keep using Apple-native grouped summary/detail patterns for selected-node detail and selected-edge inspection, with compact labeled values, grouped sections, and native empty states over shared graph descriptors rather than custom shell-local chrome.
- Utility destinations must stay split into two explicit control families:
  - the in-window bottom-panel deck for `Overview`, `Run`, `Audit`, `Templates`, and `Diagnostics`
  - dedicated auxiliary `Window` scenes for detached `Overview`, `Activity`, and `Diagnostics` inspection
- Commands and the shell command surface must route through those same destination families instead of inventing parallel panel/window toggles.
- Diagnostics-window work must stay a shell-owned auxiliary `Window` scene over those same shared projections rather than creating a second runtime lane.
- Auxiliary-window controls must stay scene-aware at the shell command layer, opening dedicated Overview, Activity, and Diagnostics `Window` scenes instead of reintroducing ad hoc shell-local window routing.

## Current status

Phase 1 landing provides:

- buildable SwiftPM package
- repo-visible opt-in target and presets
- smoke tests for codec/request-builder/tool-definition scaffolds
- smoke tests that stay preview-first but can also exercise isolated host-backed template export/import/registry plus supported node/edge create/update/delete action paths and streamed mutation events when `IntegritellentSwiftShellBridgeHost` is already built
- a bridge-host executable that exposes real shared queries through a subprocess seam
- a bridge-host executable that can bootstrap a workspace and dispatch supported `world.action.apply` node/edge create/update/delete writes
- a bridge-host executable that now appends audit-backed world events for those supported actions so the shell event stream can observe them
- host-backed Swift event subscription now polls the bridge host without first yielding preview bootstrap events, keeping preview subscription data out of subprocess mode
- shell-local selected-node and selected-edge targeting that can drive bridge-backed graph edit commands and inspection surfaces without reclassifying interaction state as shared world truth
- controller-owned graph command envelope routing so command palette/menu notifications do not grow into view-owned mutation logic
- inspector-driven node-title and edge-label edits that stay shell-local until they are applied through bridge-backed world actions
- command-layer duplicate-selected-node and duplicate-selected-edge now derive bridge-backed create actions from selected shared descriptors instead of adding shell-private duplicate models or new kernel action types
- bridge-backed node movement from AppKit drag interaction now lands beside the detail-driven node-update path, with graph-position changes still going through shared `world.action.apply`
- committed node drags now keep a shell-local pending visual projection until the next canonical workspace query confirms or removes it, reducing visual snap-back without changing graph authority
- richer detail-driven node and edge updates now round-trip additional shared fields already supported by the engine, rather than stopping at title/label-only edits
- canvas-native node creation and canvas-assisted edge creation now route through `SwiftShellApp` and shared `world.action.apply` instead of only through menu/palette commands
- canvas-native Delete/Forward Delete now routes selected node/edge deletion through `SwiftShellApp` and shared `world.action.apply`
- edge create/update dispatch now promotes the returned bridge event edge id into shell-local selection for immediate follow-up edits
- a bridge-host/runtime override path for isolated local template registry, export, and import validation
- diagnostics projections that now expose bridge mode, host-path resolution, host-derived support reporting, and preview fallback boundaries directly in the shell
- direct Swift smoke coverage for URLSession request/response transport, request-builder JSON/auth behavior, fetch stream materialization, FetchContractProjection envelope output, explicit fetch HTTP status policy, fragmented OpenAI-compatible SSE/tool-call parsing, non-streaming and streaming tool-call bridge invocation/failure propagation, malformed SSE failure handling, invalid non-streaming provider response handling, non-streaming and streaming provider rejection reporting, and explicit cancellation propagation over the Swift-shell runtime modules
- the current lane still does not claim timeout or retry support in the runtime docs
- richer inspector-driven node and edge updates now round-trip additional shared fields already supported by the engine, including node kind/geometry and edge source URL/source anchor text plus health flags
- a dedicated auxiliary overview window scene built from the same shared projections, keeping summary presentation inside native macOS scene patterns
- a dedicated auxiliary activity window scene with scene-scoped filter state over the same shared bridge-event projection
- a bounded five-option bottom-panel deck where Diagnostics is a first-class utility surface beside Overview, Run, Audit, and Templates instead of a hidden settings-only concern
- a utility-destination control model where the bottom-panel deck remains the in-window destination chooser, while detached Overview, Activity, and Diagnostics inspection remains in dedicated auxiliary `Window` scenes
- scene-aware shell controls that can open auxiliary utility windows from both Commands and the shell-local command surface without custom window bookkeeping
- a dedicated auxiliary diagnostics window scene built from the same shared runtime-root, provider, capability, template, and bridge-activity projections as the bottom-panel Diagnostics surface, keeping diagnostics inside the Apple-native opt-in shell lane instead of inventing a shell-private diagnostics service
- scene-aware shell command controls that target those auxiliary Overview, Activity, and Diagnostics window scenes directly, keeping window opening inside native SwiftUI scene composition rather than custom shell window glue
- a fully command-addressable bounded bottom-panel utility deck where Overview, Run, Audit, Templates, and Diagnostics remain peer shell surfaces under one routing model, while detached auxiliary windows remain separate scene actions

It does not yet provide:

- CI as a default lane
- a complete production kernel transport
- app-bundle packaging or notarization flow
