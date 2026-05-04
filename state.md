Current Phase: AUTO-DECOUPLE-X5 / Swift Shell Bootstrap on top of the world-kernel-first, shell-decoupled, no-shell-default build line
Current Step: SWIFT-SHELL-9 is complete. `swift-shell` now uses the bridge host for workspace bootstrap and supported `world.action.apply` node mutations, while shell-local selection remains local interaction state instead of fake kernel truth. The next step is expanding real transport coverage beyond the current node/edge subset.

Last Commit before SWIFT-SHELL-9 commit: `8f48280` `[SWIFT-SHELL-8] add process-backed query bridge`

Git HEAD summary:
- default development remains cross-platform, Ninja-only, and no-shell by default
- `IntegritellentRunnerCore` plus `shells/headless-shell/*` remain the default validation path
- optional CEF shell remains opt-in via `out/build-cef`
- `swift-shell` is now a real SwiftPM shell bootstrap with explicit module boundaries
- repo build graph now exposes an Apple-only opt-in `swift-shell` lane
- active `engine/*` and `shells/*` split remains the authority; `src/*` stays retired as an ownership root

Current build graph status:
- default no-shell path:
  - `IntegritellentRunnerCore`
  - `integri_*` core libraries
  - `integri_headless_shell`
  - `out/build-core`
- optional CEF shell path:
  - `Integritellent`
  - `IntegritellentRunner`
  - `integri_cef_shared`
  - `integri_cef_adapters`
  - `out/build-cef`
- swift-shell opt-in path:
  - `Package.swift`
  - SwiftPM executable + library targets
  - smoke tests via Swift Testing
  - `integri_swift_shell`
  - `integri_swift_shell_tests`
  - `out/build-swift-shell`
  - `ninja-release-swift-shell`
  - `ninja-build-release-swift-shell`

Current shell-api/bridge status:
- current shared shell seams are still C++-side and shell-neutral:
  - `engine/shell_api/*`
  - `engine/app/world_state_service.*`
  - `engine/contracts/envelope.h`
  - `engine/runtime/*`
- current bridge status for `swift-shell`:
  - current shell bridge is `ShellKernelBridgeClient -> FlatKernelBridgeTransport`
  - selection/hover state remains shell-local and is not bridged back as product truth
  - preview transport remains explicit and non-authoritative only for unsupported paths
  - real shared query transport now exists through `IntegritellentSwiftShellBridgeHost`
  - current Swift side prefers subprocess transport for query/list/poll surfaces when the host binary is available
  - current Swift side now also uses subprocess transport for supported `world.action.apply` node mutations
  - current preferred evolution path remains a flat contract bridge / C ABI style seam rather than direct broad C++ exposure into Swift

Swift shell bootstrap status:
- architecture stance is confirmed:
  - Apple-native opt-in shell lane
  - SwiftUI for app shell and higher-level surfaces
  - AppKit-backed graph canvas
  - URLSession for fetch and LLM transport
  - explicit kernel bridge layer
  - WKWebView only for support surfaces
- current landed status:
  - `Package.swift` exists
  - all required `Sources/*` module roots exist with compile-ready code
  - `swift build --package-path shells/swift-shell` passes
  - `swift test --package-path shells/swift-shell` passes
  - repo-level opt-in build lane wiring exists and configures/builds
  - repo-level bridge host executable exists and runs shared queries
  - build graph consistency gate passes with the new lane

Decision Notes:
- Apple SwiftUI/AppKit integration:
  - Use SwiftUI scenes as the shell composition root (`WindowGroup` for the primary launch window, dedicated `Settings` scene for preferences, command menus and keyboard shortcuts at the scene layer).
  - Cross into AppKit through the smallest bridge possible (`NSViewRepresentable`, `NSViewControllerRepresentable`, `NSHostingView`, `NSHostingController`, `NSHostingSceneRepresentation`) and keep SwiftUI as the state owner while AppKit handles imperative interaction edges.
  - Decision: `swift-shell` will keep app/window/commands in SwiftUI and isolate the graph canvas inside an AppKit bridge instead of migrating the whole shell into AppKit.
- Native window, menu, and shortcut organization:
  - Apple scene guidance keeps top-level command/menu ownership with the app or scene rather than scattering it through arbitrary views.
  - Decision: `SwiftShellApp` owns window bootstrap, menu commands, and settings routing; feature panels remain regular views, not hidden menu authorities.
- Swift Package organization:
  - Apple/Swift package guidance favors explicit executable and library targets with focused dependencies instead of a monolithic package target.
  - Decision: `swift-shell` will ship as a standalone Swift package with one executable target plus focused library targets for GraphCanvas, ShellSurfaces, FetchRuntime, LLMRuntime, KernelBridge, and WebContent.
- Swift with C / C++ boundaries:
  - Swift supports direct C++ interop, but the official guidance still requires explicit package/compiler setup and keeps interop scoped to intentional modules.
  - Decision: do not make broad direct C++ interop the v1 bridge. Prefer a narrow, replaceable flat contract seam and document C++ interop as a future evaluation path only.
- URLSession / networking organization:
  - Inference from Apple async networking guidance and the package/runtime split above: request execution, cancellation, and streaming should live in a dedicated transport/runtime module, not inside views.
  - Decision: `FetchRuntime` owns URLSession clients, request/response types, and streaming adapters; UI modules only consume typed runtime results.
- WKWebView boundary:
  - Apple macOS composition guidance supports embedding platform-specific content through dedicated wrappers rather than turning the entire interaction model into hosted web content.
  - Decision: `WKWebView` is restricted to preview/document/auth support surfaces. It is explicitly not the graph substrate.

Completed:
- context restore across:
  - `state.md`
  - architecture docs
  - contract docs
  - remediation docs
  - top-level build graph files
  - scripts
  - current shell placeholders
- Context7 review of Apple guidance for:
  - SwiftUI/AppKit integration
  - scene/window/commands organization
  - Swift package structure
  - Swift/C++ interop scope
  - WKWebView boundary decisions
- current repo reality check:
  - `swift-shell` remains placeholder-only before this implementation round
  - default no-shell/headless path remains the product-development default and must not regress
- SWIFT-SHELL-1:
  - `shells/swift-shell/README.md` rewritten to match the implementation stance
  - `shells/swift-shell/ARCHITECTURE.md` rewritten to match the actual module split
  - `shells/swift-shell/Package.swift` added
  - required module directories added:
    - `Sources/SwiftShellApp`
    - `Sources/GraphCanvas`
    - `Sources/ShellSurfaces`
    - `Sources/FetchRuntime`
    - `Sources/LLMRuntime`
    - `Sources/KernelBridge`
    - `Sources/WebContent`
  - minimal compile-ready skeletons for all required modules added
  - first SwiftPM build passes
- SWIFT-SHELL-2:
  - `SwiftShellWorkspaceController` now owns workspace bootstrap, capability lookup, event subscription, and command dispatch status
  - `ShellRootView` is reduced toward composition and routing
  - shell surface scaffolds remain formal module code rather than TODO placeholders
  - SwiftPM build still passes after the app/bootstrap refactor
- SWIFT-SHELL-3:
  - `GraphCanvasInputState` added as explicit canvas input/hit-testing state
  - AppKit canvas now tracks hovered node/edge/canvas targets
  - keyboard pan/reset scaffolds added without moving graph truth into the shell
  - edge hit-testing scaffold added over bridge-projected descriptors
  - SwiftPM build still passes after the canvas deepen step
- SWIFT-SHELL-4:
  - `KernelBridgeCodec` added for flat envelope/workspace/capability/dispatch serialization scaffolds
  - `KernelBridgeBoundaryDescriptor` added so transport mode is explicit
  - preview bridge is now consumed through `ShellKernelBridgeClient` over `FlatKernelBridgeTransport`
  - current preview transport remains clearly marked as non-production and C ABI-oriented in future evolution notes
  - SwiftPM build still passes after the bridge seam refinement
- SWIFT-SHELL-5:
  - `FetchRequestBuilder` added for explicit request construction
  - `FetchStreamingAccumulator` added to materialize stream output without pushing that concern into views
  - `FetchContractProjection` added so fetch runtime can project response/chunk results into shared-envelope-shaped events
  - URLSession fetch lane remains runtime-owned rather than UI-owned
  - SwiftPM build still passes after the fetch refinement
- SWIFT-SHELL-6:
  - `LLMProviderCatalog` added so provider registration stays runtime-level and inspectable
  - `ToolCallBridge.capabilityPlaneBridge` added so tool invocation flows back through capability-plane dispatch instead of UI callbacks
  - capability descriptors can now project into `LLMToolDefinition` scaffolds through one helper
  - LLM runtime remains provider/runtime infrastructure, not a second workflow engine
  - SwiftPM build still passes after the LLM runtime refinement
- SWIFT-SHELL-7:
  - `AW_BUILD_SWIFT_SHELL` added as an Apple-only opt-in CMake switch
  - `integri_swift_shell` and `integri_swift_shell_tests` custom targets added
  - `ninja-debug-swift-shell` / `ninja-release-swift-shell` plus build/workflow presets added
  - `scripts/check_boundaries.ps1 -EnforceBuildGraphConsistency` updated and passes
  - `docs/architecture/swift-shell-build-lane.md` added
  - source-of-truth docs updated to describe `swift-shell` as an active opt-in bootstrap, not a placeholder
  - Swift smoke tests added and passing
  - repo-level configure/build for the swift-shell preset passes
- SWIFT-SHELL-8:
  - `IntegritellentSwiftShellBridgeHost` added as a shell-owned bridge host executable
  - `ProcessBackedKernelTransport` added on the Swift side with host discovery and preview fallback
  - world-state query now runs through shared `BuildWorldStateServiceResponse` when the host is available
  - capability lookup now runs through shared `BuildCapabilityRegistryListResponse` when the host is available
  - event polling now has a real bridge-host query path, still projected into shell envelopes on the Swift side
  - bridge-host CLI smoke checks pass for `query-world-state` and `list-capabilities`
  - Swift and repo-level tests/builds still pass after the bridge-host landing
- SWIFT-SHELL-9:
  - bridge host now exposes `ensure-bootstrap-workspace`
  - bridge host now exposes `apply-world-action` wrapping shared `ApplyWorldStateAction`
  - Swift transport auto-bootstraps a workspace when the real db is empty
  - Swift transport now dispatches supported `world.action.apply` mutations through the bridge host
  - graph canvas node selection is now kept local instead of routed as fake kernel command traffic
  - command palette now includes a real `node.create` path over shared world action transport
  - end-to-end host smoke passes for:
    - bootstrap workspace
    - create node
    - re-query resulting world state

In Progress:
- no further phase-1 commits are in progress
- next implementation pressure is:
  - replace more preview transport with real flat-contract kernel bridge behavior
  - deepen graph editing beyond selection/pan/zoom scaffolds
  - evaluate app-bundle packaging and CI policy for the Apple lane

Next:
- route more world actions and edge mutations through the bridge host instead of preview fallback
- add first real graph edit commands over the bridge
- add richer fetch/LLM smoke paths once a non-preview bridge exists
- decide whether the Apple lane gets explicit CI or remains local-only until the bridge is real

Build commands:
- default core/headless path:
  - `./scripts/configure.ps1 -Preset ninja-release`
  - `./scripts/build.ps1 -Preset ninja-build-release`
  - `./scripts/test.ps1 -Preset ninja-test-release`
  - `./scripts/selfcheck.ps1 -Preset ninja-selfcheck-release`
- optional CEF path:
  - `./scripts/configure.ps1 -Preset ninja-release-cef`
  - `./scripts/build.ps1 -Preset ninja-build-release-cef`
- swift-shell opt-in path:
  - `swift build --package-path shells/swift-shell`
  - `swift test --package-path shells/swift-shell`
  - `./scripts/configure.ps1 -Preset ninja-release-swift-shell`
  - `./scripts/build.ps1 -Preset ninja-build-release-swift-shell`
  - `cmake --preset ninja-release-swift-shell`
  - `cmake --build --preset ninja-build-release-swift-shell`
  - `out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost`

Test commands:
- `swift build --package-path shells/swift-shell`
- `swift test --package-path shells/swift-shell`
- `cmake --preset ninja-release-swift-shell`
- `cmake --build --preset ninja-build-release-swift-shell`
- `printf '{"operation":"list-capabilities","params":{"actor":"local_user"}}' | out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost`
- `printf '{"operation":"query-world-state"}' | out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost`
- `printf '{"operation":"ensure-bootstrap-workspace"}' | out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost`
- `printf '{"operation":"apply-world-action","action":{"type":"node.create",...}}' | out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost`
- `cmake --build out/build-swift-shell --target integri_swift_shell_tests`
- `pwsh -NoLogo -NoProfile -File ./scripts/check_boundaries.ps1 -EnforceBuildGraphConsistency`
- `./scripts/selfcheck.ps1 -Preset ninja-selfcheck-release`

Risks:
- the repo does not yet expose a production-ready Swift bridge into the shared kernel/runtime contracts, so the first bridge landing must stay explicit and narrow without pretending to be complete
- subprocess transport still covers only a subset of mutation surfaces, so unsupported dispatch still falls back to preview transport
- adding a new shell lane can accidentally contaminate default presets or CI gates if the build graph is not kept opt-in
- the graph canvas scaffold can drift into a shell-private world model if descriptor ownership is not kept at the bridge boundary
- streaming fetch/LLM scaffolds can drift into UI-owned networking if runtime boundaries are not enforced early

Rollback notes:
- keep `state.md` local-only
- do not change the default `AW_BUILD_CEF_SHELL=OFF` / headless-first path
- do not make `swift-shell` a default build target
- do not reintroduce shell semantics into `engine/*`
- do not use WKWebView as a temporary graph wrapper or compatibility substrate
