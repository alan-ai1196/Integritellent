# Integritellent Swift Shell Architecture

## Purpose

`swift-shell` is the Apple-native shell lane built on top of the existing world-kernel-first repository line.

It exists to prove three things simultaneously:

1. the world/kernel contracts remain the product truth
2. an Apple-native shell can be first-class without becoming a second runtime authority
3. the default core/headless build path can stay untouched while a native shell lane grows beside it

## Phase 1 scope

Phase 1 is intentionally a bootstrap phase, not a parity phase.

The required landing is:

- a buildable Swift package
- explicit module boundaries
- a real AppKit-backed graph canvas scaffold
- a real fetch runtime scaffold
- a real external LLM runtime scaffold
- a real kernel bridge scaffold
- an explicit opt-in build lane

The required non-goals are:

- CEF parity
- a web-wrapper compatibility shell
- a shell-private world model
- broad direct C++ engine exposure inside Swift

## Layering

```text
SwiftShellApp
  -> GraphCanvas
  -> ShellSurfaces
  -> FetchRuntime
  -> LLMRuntime
  -> WebContent
  -> KernelBridge

KernelBridge
  -> shared command/query/event envelopes
  -> shared capability/policy/runtime concepts
  -> future flat-contract / C ABI transport seam
```

## Technology split

### SwiftUI

Used for:

- app lifecycle
- window and settings scenes
- auxiliary overview, activity, and diagnostics utility windows through dedicated `Window` scenes
- command/menu ownership, including scene-aware auxiliary-window controls
- high-level shell composition
- inspectors, settings, and panel chrome

### AppKit

Used for:

- graph canvas view
- high-frequency pointer and keyboard handling
- hit-testing
- rendering primitives that should not be hidden behind a web view

The AppKit bridge is intentionally small and explicit.

### URLSession

Used for:

- fetch transport
- progressive streaming transport
- external LLM provider calls
- cancellation and timeout handling

Networking belongs in runtime modules, not views.

### Flat bridge boundary

`KernelBridge` is intentionally modeled as a narrow shell-local client over flat DTOs and envelope-like messages.

Current rule:

- prefer a replaceable flat contract seam
- document C++ interop as a future evaluation path only
- do not directly import broad C++ engine internals into Swift v1

Current bootstrap transport modes are:

- preview in-memory transport for bring-up and still-unimplemented mutation paths
- subprocess bridge-host transport for real shared query surfaces such as world-state and capability registry
- subprocess bridge-host transport for supported `world.action.apply` node and edge create/update/delete mutations, with preview fallback only where shared transport is still missing
- subprocess bridge-host transport for audit-backed polling of streamed world-action events emitted by those supported mutations
- host-backed event subscription does not emit preview bootstrap data before host polling; preview subscription remains only in explicit preview transport mode
- subprocess bridge-host transport for current template registry listing, current-workspace template export, and selected-template import
- subprocess bridge-host transport can also be pointed at explicit workspace-db, templates, and appdata roots for deterministic local development and smoke validation without changing default runtime locations

### WKWebView

Used only for:

- preview surfaces
- document surfaces
- auth/login surfaces

It is explicitly excluded from:

- graph rendering
- core shell composition
- workflow graph truth

## Module boundaries

### `SwiftShellApp`

Owns dependency wiring and shell bootstrap.
It may coordinate module composition, but it must not become a new semantic authority.

### `GraphCanvas`

Consumes graph descriptors projected by the bridge and emits shell interaction commands back through the bridge.
It owns camera, selection, hit-testing, and rendering state, but not graph truth.
Node selection, edge selection, hover, and camera remain shell-local interaction state under SwiftUI/AppKit ownership and are not projected back as fake kernel truth.
Selected-edge inspection follows the same boundary: shell-local edge selection may choose which shared edge descriptor a detail surface shows, but the inspected edge state remains read-only shell presentation state rather than shared world truth.
When a graph edit is driven from the current shell selection, that local state is used only to choose the mutation target; the actual create/update/delete still goes through the shared bridge host and `world.action.apply`.
Duplicate-selected-node and duplicate-selected-edge follow the same boundary: Swift shell derives `node.create` / `edge.create` actions from the selected shared descriptors and sends those commands through the bridge instead of inventing duplicate-specific kernel actions or mutating a shell-owned graph.
The same rule now applies to node movement too: AppKit drag state stays shell-local, and the committed move is expressed as a shared bridge-backed position update rather than a shell-private canvas mutation.
The current AppKit bridge now also exposes a narrow callback seam for canvas-native creation gestures, so double-click node creation and modifier-assisted edge creation can stay canvas-local until they are handed back to `SwiftShellApp` for bridge-backed mutation dispatch.
It also exposes a narrow keyboard callback for deleting the current shell-local selection.
The canvas decides only which local selection target was requested; `SwiftShellApp` still builds and dispatches the shared node/edge delete action.
Committed node drags may be rendered through an explicit pending canvas projection while the bridge round trip is in flight, but that projection is shell-local presentation continuity and is reconciled away against the next queried workspace snapshot.
Bridge-created or bridge-updated edge ids may be reflected back into shell-local selection so the next Inspector or keyboard command targets the shared edge that the bridge just reported.

### `ShellSurfaces`

Hosts shell-local surfaces over shared descriptors and results.
Panels remain presentation surfaces, not hidden runtime owners.
They should be able to present:

- machine-canonical metadata
- structured exchange payloads
- narrative notes

as separate layers rather than treating Markdown as canonical runtime truth.
The current bootstrap now does this for template registry entries in the Swift shell template panel.
The panel also filters templates by structured fields rather than narrative file scraping.
It now also provides menu/panel command paths for refreshing the template registry, exporting the current workspace, and importing the selected template with structured import presets.
The command palette and shell command menu now route real sample node and edge create/update/delete mutations through the bridge instead of stopping at shell-local placeholders.
They also expose duplicate selected node and duplicate selected edge as command-layer affordances over the existing bridge-backed create world actions.
Those graph mutation routes now converge through `SwiftShellWorkspaceController`'s graph command envelope seam, keeping `ShellRootView` as notification/composition glue rather than a growing command-logic owner.
The same boundary applies when those commands operate on the current shell selection: selected-node and selected-edge targeting stays shell-local, while the resulting graph mutation remains bridge-backed shared world truth.
Current node-update coverage now includes both detail-driven title/note edits and bridge-backed node movement from AppKit drag interaction, with matching smoke coverage at the bridge layer.
Canvas-native node creation and canvas-assisted edge creation now also route back through `SwiftShellApp` and the shared bridge instead of remaining menu- or command-surface-only affordances.
Canvas-native Delete/Forward Delete now follows the same route for the current selected node or edge.
The actual delete still flows through bridge-backed `world.action.apply`, and the keyboard path does not make selection or hover state authoritative.
After edge create/update dispatch succeeds, the shell selection can follow the returned bridge event id so follow-up detail edits and keyboard deletes are aligned with shared world state.
The current host-backed smoke path also validates streamed edge update/delete events in addition to node-created events, so the poll-based audit/event seam is exercised across the current sample graph mutations.
The audit panel now consumes that nested event shape directly, showing action names and correlation/workspace context instead of only wrapper event labels.
Command/status feedback now uses that same projection for successful graph mutations, so the shell surfaces are not split between a rich audit model and a generic toolbar-status model.
The streamed event subscription path now also updates shell status feedback for world-action and bridge-error events instead of confining that richer event shape to the audit panel only.
The Run panel now also surfaces recent acknowledged bridge activity from that same projection layer, so runtime activity is readable in more than one shell surface without introducing another event model.
That surface now uses native SwiftUI summary patterns (`GroupBox`, `LabeledContent`, `ContentUnavailableView`) rather than custom shell-specific chrome for utility-state presentation.
It now also uses a native segmented filter over the shared event scopes, keeping the scope count within the range Apple recommends for segmented controls.
Inspector and related detail surfaces should use the same Apple-native summary/detail pattern for selected-node detail, selected-edge inspection, and recent graph activity, with compact labeled values, grouped summary sections, and native empty states driven by the shared bridge-event projection instead of a shell-private activity model.
When an edge is selected, the inspector may use that shell-local target to choose which shared edge descriptor is shown, but the rendered edge metadata and recent edge activity remain read-only shell projections over shared graph/event data rather than a second graph authority.
The Inspector now also hosts richer detail-driven edit controls over shared node and edge fields. Those edit drafts remain shell-local UI state, but applying them routes back through `SwiftShellApp` into bridge-backed `world.action.apply` mutations instead of inventing an inspector-local edit path.
The current detail loop now covers richer node updates for shared kind/position/size fields and richer edge updates for shared source URL, source anchor text, plus health flags (`weakened` / `broken`) where the bridge already supports them.
The Audit panel now also uses a native segmented filter and grouped summary rows over that same projection, rather than treating the event stream as an undifferentiated raw list.
The top-level shell header now also uses a compact native segmented summary over the same projection, so high-level runtime overview is not split away from the shell chrome.
The bottom-panel deck now also includes an Overview surface built from the same shared projections, using Apple-native grouped summary patterns instead of a bespoke dashboard model.
That overview now also exposes a higher-level activity breakdown and latest-by-scope summary over the shared bridge-event projection, still without introducing a shell-private runtime model.
Diagnostics follows that same rule in two forms: it is a first-class bottom-panel utility surface in the bounded five-option panel deck, and it is also available as a detached auxiliary Diagnostics window. Both forms project the same shared runtime-root, provider, capability, template, and bridge-activity data instead of creating separate shell-local diagnostics truth.
That diagnostics projection now also makes the current bridge seam explicit by surfacing transport mode, host-path resolution, host-derived support reporting, and preview fallback boundaries in the same existing utility surface rather than a second diagnostics subsystem.
The shell now also exposes that overview through a dedicated auxiliary `Window` scene, which keeps summary/utility presentation aligned with Apple’s macOS scene model instead of overloading the primary workspace window.
The shell now also exposes a dedicated Activity window that keeps its scope selection scene-scoped via `@SceneStorage`, matching Apple’s guidance for per-window ephemeral state instead of pushing that state back into app-global shell models.
The same auxiliary-window pattern now also ships a dedicated Diagnostics window: a singleton Apple-native `Window` scene built from the same shared runtime-root, provider, capability, template, and bridge-activity projections as the Diagnostics bottom-panel surface. That window stays read-only and compositional, using grouped native utility layouts over those existing projections instead of inventing a shell-private diagnostics subsystem or a second control plane.
Those auxiliary windows are opened from the shell command layer through scene-aware controls that target dedicated scene identities, which keeps Overview, Activity, and Diagnostics in SwiftUI `Commands` plus `Window` composition rather than custom shell-local window bookkeeping.
The command palette now uses that same scene-aware opening path, so auxiliary-window access is available from both the menu bar and the shell-local command surface without duplicating per-window state or scene routing logic.
The same command-layer model now also addresses the full bounded bottom-panel deck directly, so Overview, Run, Audit, Templates, and Diagnostics remain peer utility surfaces under one segmented-deck routing model rather than accumulating per-panel command glue. The command palette submits those panel actions back through the shell command layer, while detached Overview, Activity, and Diagnostics windows remain separate scene actions.
For the bottom-panel selector, the shell keeps the utility deck to five mutually exclusive options. That stays within Apple-native segmented-control guidance because the selector is a short, mode-like choice over peer utility surfaces rather than a replacement for navigation chrome.
The settings surface also exposes the active bridge runtime roots so path overrides remain explicit shell configuration instead of hidden process state.

### Utility destination control model

Swift shell currently has three utility-destination layers, each with a different ownership boundary:

1. shell chrome summaries such as the header summary and inspector projections
2. the bounded bottom-panel deck inside the main workspace scene
3. detached auxiliary utility windows with their own SwiftUI scene identities

The important architectural rule is that these are presentation destinations, not new runtime authorities.
They all consume existing shared projections:

- workspace graph snapshots
- capability and template registry summaries
- provider inventory
- bridge-event and audit projections
- explicit bridge runtime-root metadata where available

Selected-node detail and selected-edge inspection belong in this same presentation layer.
They may be driven by shell-local interaction state, but they still render queried shared graph projections and shared bridge-event projections and must not be treated as a second graph authority or a second editable graph state.

The current destination split is:

- bottom-panel deck: `Overview`, `Run`, `Audit`, `Templates`, `Diagnostics`
- auxiliary windows: `Overview`, `Activity`, `Diagnostics`

That split is deliberate.
The bounded deck is the right Apple-native place for short mutually exclusive utility choices inside the primary workspace window.
Detached windows are the right Apple-native place for utility destinations that benefit from separate scene lifetime, window placement, or scene-scoped ephemeral state.

The command system must preserve that split:

- bottom-panel commands change shell-local panel selection
- auxiliary-window commands open dedicated `Window` scenes
- command palette actions route back through those same control families rather than inventing another routing layer

This keeps Swift shell aligned with native macOS scene patterns while avoiding a shell-private navigation or diagnostics subsystem.

### `FetchRuntime`

Owns typed URLSession transport.
Its outputs are shaped for later kernel/capability integration instead of being trapped in UI-only types.
The runtime now also has direct smoke coverage for URLSession request/response transport, stream materialization, cancellation propagation, and explicit HTTP status policy over the fetch layer.
Non-2xx responses remain structured data by default, and callers can opt into fail-closed behavior through `FetchPolicy.failOnHTTPErrorStatus` for both one-shot and streaming requests.
`FetchContractProjection` completed/chunk event coverage keeps fetch output shaped as shared-envelope-compatible events before any shell surface consumes it.
Request-builder coverage verifies JSON request construction and authorization behavior without moving request assembly into views.
This document still does not treat timeout/retry behavior as part of the current runtime contract.

### `LLMRuntime`

Owns provider abstraction and streaming/tool-call transport.
It does not become a new workflow engine or policy bypass.
The current OpenAI-compatible provider now also hardens SSE parsing for CRLF, multiline `data:` fragments, malformed stream payloads, fragmented tool-call assembly, invalid non-streaming response rejection, non-streaming and streaming provider rejection reporting, explicit cancellation propagation, and `[DONE]` termination, and its smoke coverage exercises streamed text plus fragmented tool-call assembly over the FetchRuntime abstraction.
Non-streaming tool calls and completed streaming tool-call deltas now invoke `ToolCallBridge` through the declared request tool id, keeping tool execution in the capability-plane bridge path instead of shell views.
Non-streaming and streaming bridge invocation failures propagate back to the runtime caller.
Timeout/retry behavior is still not part of the current documented shell-runtime contract.

### `KernelBridge`

Owns:

- workspace graph query scaffolds
- command dispatch scaffolds
- event stream subscription scaffolds
- capability lookup scaffolds
- preview transport scaffolds for shell bring-up

This is the only module allowed to know both shell DTOs and shared contract-facing shapes.
It should keep future asset metadata structured so shells do not need Markdown scraping for lifecycle, lineage, or promotion fields.

### `WebContent`

Owns embedded web content surfaces and placeholder roles.
Those surfaces are auxiliary and can be omitted without destroying the graph workflow shell.

## Build-lane rule

`swift-shell` must remain opt-in.

That means:

- default `ninja-release` still builds the core/headless lane
- CEF remains a separate opt-in shell lane
- `swift-shell` gets its own explicit build entry points
- no default CI or default presets may start depending on Swift shell artifacts

## Current migration stance

The current shell bootstrap may use preview/sample bridge data to prove module wiring and canvas bring-up.
That preview data is scaffolding only and must stay clearly separated from product truth.

The long-term target remains:

- shared contracts as the source of truth
- explicit bridge DTOs as projection layers
- shell code as consumers of those projections
