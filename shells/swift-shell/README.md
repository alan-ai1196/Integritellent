# Integritellent Swift Shell

`swift-shell` is the Apple-native shell lane for Integritellent.

It is not product truth, not a second kernel, and not a CEF compatibility wrapper.
It is an opt-in shell that consumes the same world-kernel, contract, policy, runtime, storage, and sync semantics as the rest of the repository.

## Current status

Phase 1 is now active.

This directory contains a real SwiftPM shell skeleton with explicit modules for:

- `SwiftShellApp`
- `GraphCanvas`
- `ShellSurfaces`
- `FetchRuntime`
- `LLMRuntime`
- `KernelBridge`
- `WebContent`

The current landing is intentionally narrow:

- SwiftUI owns app bootstrap, windows, menus, settings, and high-level shell composition.
- AppKit owns the graph canvas bridge and high-bandwidth input/rendering scaffold.
- URLSession owns fetch and external LLM transport.
- `KernelBridge` owns shell-to-kernel query/command/event scaffolding.
- `WKWebView` exists only as an auxiliary content surface.
- future asset metadata must be shown as layered machine metadata, structured exchange data, and narrative notes rather than parsed from Markdown at runtime.

## Non-negotiable boundaries

- Do not move shell semantics back into `engine/*`.
- Do not create a shell-private world model.
- Do not use `WKWebView` as the graph substrate.
- Do not treat `swift-shell` as the default build path.
- Do not add temporary CEF or web-wrapper compatibility layers.

## Build

Direct SwiftPM build:

```bash
swift build --package-path shells/swift-shell
```

Direct SwiftPM tests:

```bash
swift test --package-path shells/swift-shell
```

The repository build graph also treats `swift-shell` as an explicit opt-in lane.
That lane must never affect the default `out/build-core` headless/core path.

Repository preset lane:

```bash
cmake --preset ninja-release-swift-shell
cmake --build --preset ninja-build-release-swift-shell
```

Isolated local runtime roots can be overridden for shell bring-up and smoke paths with:

- `INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB`
- `INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR`
- `INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR`

Those overrides are consumed by the subprocess bridge host so Swift shell can query, export, import, and refresh template registry state against a deterministic local runtime root without changing the repository default paths.
If only `INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR` is provided, the shell now derives its workspace DB path from `<appdata>/workspace/integritellent.db` so host-backed import/export/query flows stay aligned.

Auxiliary utility windows follow the same Apple-native `Window` scene pattern as the main shell.
Overview, Activity, and Diagnostics are the current shipped examples.
Diagnostics is intentionally available in two shell-owned forms:

- as a first-class Diagnostics surface in the bottom-panel deck
- as a dedicated auxiliary Diagnostics window for detached inspection

Both forms stay read-only and are built from the same shared runtime-root, provider, capability, template, and bridge-activity projections rather than a shell-private diagnostics model.
The shell command layer opens the auxiliary windows through scene-aware controls, so Overview, Activity, and Diagnostics stay attached to dedicated scene identities instead of being treated like ad hoc panel toggles.

## Utility destination control model

Swift shell currently uses two explicit utility-destination families:

- the in-window bottom-panel deck for `Overview`, `Run`, `Audit`, `Templates`, and `Diagnostics`
- dedicated auxiliary `Window` scenes for detached `Overview`, `Activity`, and `Diagnostics` inspection

That split is intentional.
The bottom-panel deck stays a bounded segmented-control choice over peer utility surfaces inside the main workspace window, which keeps it aligned with Apple-native macOS utility patterns instead of turning it into custom navigation chrome.
Detached inspection uses native `Window` scenes, so utility work that benefits from its own scene lifetime does not get forced back into panel toggles.

Commands and the shell command palette target those same two destination families.
They do not create a second window-routing system or a second panel-selection model.

The control state itself remains shell-local presentation state:

- panel selection stays in the shell surface state
- auxiliary window opening stays in SwiftUI scene routing
- node selection, edge selection, hover, camera, and panel visibility stay under SwiftUI/AppKit shell ownership and do not become kernel truth
- selected-node and selected-edge edit commands use that shell-local interaction state only to choose targets; the actual create/update/delete mutation still goes through the shared bridge host and `world.action.apply`
- duplicate-selected-node and duplicate-selected-edge use shell-local selection only to choose the source descriptor; the duplicate itself is dispatched as bridge-backed `node.create` / `edge.create`, not as shell-private graph state or a new kernel action
- selected-node and selected-edge inspection use that same shell-local interaction state only to choose which shared graph projection a detail surface presents; the inspected state itself does not become kernel truth and remains read-only until a bridge-backed mutation command is invoked
- when an edge is selected, the Inspector may show edge metadata and recent edge activity, but both remain shell-native read-only projections over shared descriptors and shared bridge-event data rather than shell-owned graph truth

Bridge-backed node movement is now part of the current graph-editing loop.
AppKit canvas drag state remains shell-local interaction state, but committing a node drag now dispatches a shared bridge-backed position update instead of leaving the move as shell-only preview state.
While that bridge round trip is in flight, Swift shell may render an explicit pending canvas projection for the moved node so the graph does not visually snap back before the canonical workspace reload arrives.
That projection is shell-local presentation continuity only and is reconciled away once shared world state catches up.
The canvas now also supports two bridge-backed native creation gestures:

- double-click empty canvas to create a node at that graph position
- Option-Command-click a second node while a source node is already selected to create an edge between them
- Delete/Forward Delete on a selected node or edge requests the matching bridge-backed delete mutation through `SwiftShellApp`

When the bridge reports a created or updated edge id, Swift shell promotes that edge into shell-local selection so follow-up Inspector edits and Delete shortcuts target the real bridge-created edge.
That selection remains presentation state only.

When Swift shell presents selected-node detail or selected-edge inspection, those views should stay in Apple-native utility/detail patterns such as grouped summary sections, compact labeled rows, and native empty states. They are read-only shell presentations over shared graph data until a bridge-backed mutation command is explicitly invoked.
The current Inspector now also provides richer detail-driven bridge-backed edits for shared node and edge fields. Those edit controls remain shell-local UI state, while the resulting mutations still route back through `SwiftShellApp` and the shared bridge host.
When the subprocess bridge host is present, diagnostics support reporting is now derived from the host’s `describe-bridge-support` operation rather than a purely Swift-declared support matrix. Preview-only mode remains explicit when the host is absent.

The data shown by those destinations still comes from shared projections such as:

- workspace graph snapshots
- capability registry counts
- template registry entries
- provider inventory
- bridge-event and audit projections

## Module map

### `SwiftShellApp`

Owns:

- app bootstrap
- `WindowGroup` and `Settings` scenes
- top-level dependency composition
- shell startup routing

This layer is shell composition only.
It is not kernel authority.

### `GraphCanvas`

Owns:

- AppKit-backed canvas host
- camera state
- selection state
- node and edge rendering scaffolds
- hit-testing and input scaffolds

This layer consumes bridge descriptors.
It does not redefine the workflow graph model.
Node selection, edge selection, and hover remain shell-local interaction state under SwiftUI/AppKit ownership.
Selected-edge inspection follows the same rule: the shell may use local edge selection to choose which shared edge descriptor to inspect, but it must not turn inspected edge state into shell-private graph truth.
Canvas-local drag/hover state follows the same boundary. The current node-move loop now uses shell-local drag state only to choose a position update target, then dispatches the actual move through the shared bridge host rather than mutating graph truth inside `GraphCanvas`.
The canvas can render pending node positions after a committed drag, but those pending positions are not canonical graph data and are removed when the queried workspace confirms or invalidates them.

### `ShellSurfaces`

Owns:

- command palette scaffold
- command palette now includes real sample node/edge create/update/delete world-action commands over the bridge, plus duplicate-selected-node and duplicate-selected-edge affordances built on the same bridge-backed create paths
- the shell command menu now exposes the same sample node and edge create/update/delete actions plus selected node/edge duplicate commands, instead of leaving graph mutation paths palette-only
- graph mutation command surfaces now route through a controller-owned graph command envelope factory instead of accumulating per-command mutation helpers in the root view
- shell-local selected-node and selected-edge targeting may be used to choose mutation targets, but the mutations themselves still remain bridge-backed shared world actions rather than shell-private graph edits
- selected-node detail and selected-edge inspection should remain Apple-native utility/detail presentations over shared graph projections rather than custom shell-local inspector truth
- current node-update coverage now includes richer detail-driven node edits for shared kind/position/size fields plus bridge-backed node movement from AppKit drag interaction
- edge detail updates now also round-trip shared edge source URL, source anchor text, and health flags (`weakened` / `broken`) through the bridge-backed update path
- canvas-native node and edge creation now route through `SwiftShellApp` and the bridge instead of staying menu-only or command-palette-only
- host-backed smoke now covers streamed edge update/delete events as well as node-created events, so the current audit/event path is verified across the shipped sample graph mutations
- inspector scaffold
- run panel scaffold
- audit panel scaffold
- audit panel now projects nested host-backed world-action names, channels, correlations, and workspace hints instead of only raw wrapper event names
- command/status feedback now uses the same nested host-backed event projection, so successful graph mutations report action/target/correlation context instead of only generic bridge acceptance text
- streamed world-action and bridge-error events now also refresh the shell status line through that same projection instead of leaving streamed feedback disconnected from the shell chrome
- the Run panel now reuses the same acknowledged event projection to show recent bridge activity, instead of leaving runtime activity legible only in the audit panel
- the Run panel now uses native `GroupBox`, `LabeledContent`, and `ContentUnavailableView` patterns for recent activity and runtime summary, in line with Apple’s macOS SwiftUI guidance for utility-style surfaces
- the Run panel now adds a native segmented activity-scope filter over those same summaries, which stays within Apple’s recommended range for segmented controls and avoids inventing custom filter chrome
- the Inspector now follows the same native summary/detail pattern for selected-node detail, selected-edge inspection, and related graph activity, instead of a flat stack of text rows
- when an edge is selected, the Inspector now shows edge metadata and recent edge activity using the existing shared event projection instead of a shell-private inspector activity model
- the Audit panel now uses a native segmented filter plus grouped summary rows over the shared event projection, instead of a raw unfiltered event list
- the top-level shell header now uses the same event-aware summary approach, with a compact native segmented scope control and summary rows instead of a bare title/status stack
- the bottom-panel deck now includes an Overview surface that uses the same Apple-native grouped summary patterns for workspace, contracts, and bridge activity instead of introducing a custom dashboard style
- the Overview surface now adds a higher-level bridge activity breakdown and “latest by scope” summary using the same grouped native summary pattern, rather than forcing users to infer that from raw lists
- the bottom-panel deck treats Diagnostics as a first-class peer beside Overview, Run, Audit, and Templates, keeping the utility deck to a bounded five-option segmented control that still fits Apple-native guidance for compact mutually exclusive choices
- the shell now also exposes that overview through a dedicated auxiliary window scene, instead of forcing all shell-wide summary work into the main window layout
- the shell now also exposes a dedicated Activity window with scene-scoped filter state, so runtime activity can be inspected in an auxiliary window without coupling that filter to the main workspace scene
- the command palette now also opens the auxiliary Overview, Activity, and Diagnostics windows, so scene-aware utility access is not limited to the menu bar
- the command palette and Shell menu now submit the same full bounded bottom-panel deck commands back through the shell command layer, so Overview, Run, Audit, Templates, and Diagnostics stay peer utility surfaces while the detached auxiliary windows remain separate scene actions
- the shell now also exposes a dedicated Diagnostics window built from the same shared runtime-root, provider, capability, template, and bridge-activity projections as the Diagnostics bottom-panel surface, keeping diagnostics in SwiftUI shell composition instead of inventing a new runtime authority
- the shell command layer now treats Overview, Activity, and Diagnostics as scene-aware auxiliary-window actions, keeping window control aligned with Apple-native `Commands` plus dedicated `Window` scenes instead of custom shell-local window registries
- the shell now keeps all utility destinations under one explicit control model: a bounded five-option bottom-panel deck for in-window inspection, plus separate auxiliary windows when Overview, Activity, or Diagnostics need detached scene lifetimes
- Diagnostics now exposes bridge transport mode, host-path resolution, host-derived support reporting, and preview fallback boundaries directly in the existing diagnostics surface/window instead of leaving those seams implicit
- host-backed event subscription now polls bridge-host events directly and no longer emits a preview bootstrap event ahead of subprocess transport results
- template panel over structured template registry entries with search/filter, refresh, current-workspace export, structured import presets, selected-template import actions, and matching command/menu paths
- by default, shell-driven template export targets the user template library so refreshed registry entries can immediately show the new template
- shell settings now surface the active bridge runtime roots so isolated local/dev overrides are visible instead of hidden transport state
- shell-driven template export now reselects the exported template entry after the registry refresh when it is visible
- settings panel scaffold

### `FetchRuntime`

Owns:

- `FetchClient`
- `FetchRequest`
- `FetchResponse`
- `FetchStreaming`
- `FetchPolicy`

This layer is URLSession-based and is prepared to feed shared contracts rather than becoming a shell-only black box.
It now also has direct Swift smoke coverage for request/response transport, streaming accumulation, cancellation propagation, and explicit HTTP status handling over the fetch layer.
By default, non-2xx HTTP responses remain structured `FetchResponse` values so callers can decide how to project them into shared contracts.
Callers that need fail-closed behavior can opt into `FetchPolicy.failOnHTTPErrorStatus`, which applies to both one-shot and streaming fetches.
Smoke coverage now also locks the `FetchContractProjection` event shape for completed responses and chunks, keeping fetch output ready for shared envelope/event consumers instead of UI-only parsing.
Request-builder smoke coverage now verifies JSON payload/header construction and the no-token authorization path.
The current runtime slice still does not claim timeout/retry support.

### `LLMRuntime`

Owns:

- `LLMProvider`
- `OpenAICompatibleProvider`
- `LocalLLMProvider`
- `LLMStreaming`
- `ToolCallBridge`

This layer is runtime/provider infrastructure.
It is not a second workflow engine.
The current runtime now also hardens OpenAI-compatible SSE parsing for CRLF, multiline `data:` fragments, malformed stream payloads, fragmented tool-call assembly, invalid non-streaming response rejection, non-streaming and streaming provider rejection reporting, explicit cancellation propagation, and `[DONE]` termination.
For OpenAI-compatible responses, parsed non-streaming tool calls and completed streaming tool-call deltas now invoke `ToolCallBridge` by matching the returned tool name to the declared request tool id, then routing the invocation through the configured capability bridge.
Non-streaming and streaming tool invocation failures propagate back to the runtime caller instead of being swallowed by the provider.
Timeout/retry behavior is still not presented as part of the current shell-runtime contract.

### `KernelBridge`

Owns:

- query bridge scaffold
- command dispatch scaffold
- event subscription scaffold
- capability lookup scaffold
- flat DTO/envelope projection scaffold
- subprocess bridge-host transport scaffold for real shared queries
- supported real world-action dispatch scaffold for sample node and edge create/update/delete mutations
- audit-backed event subscription flow for host-backed world actions on the subprocess transport

This is the hard boundary between Apple-native shell code and shared product semantics.

### `WebContent`

Owns:

- `WKWebView` host scaffold
- preview/document/auth placeholders

It is a support subsystem only.

## Current implementation rule

If a new `swift-shell` change conflicts with:

- world-kernel-first architecture
- shell decoupling
- no-shell default build
- capability-plane governance
- command/query/event envelope transport

the shared architecture wins and the shell must adapt.
