# Refactor Roadmap

This roadmap tracks the active architecture work.
If it conflicts with the current source-of-truth docs, the source-of-truth docs win.

## Authority Set

The current authority set is:

- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/world-service-evolution.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/structured-data-authority.md`
- `docs/contracts/asset-manifest.md`
- `docs/contracts/template-release-manifest.md`
- `docs/contracts/template-registry-entry.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`
- `docs/architecture/build-graph-decoupling.md`

Historical audits and earlier remediation notes may remain for context, but they do not override the files above.

## Current Priority Override

The current top priority is build-graph decoupling.
This is not a pause in the AUTO refactor line; it is the current phase of that line.

Supporting contract work may continue in parallel when it:

- reinforces world-kernel-first semantics
- reduces future shell ambiguity
- does not interrupt the active swift-shell/bootstrap line
- does not force a premature runtime rewrite

The priority order is now:

1. split core from CEF at configure/build/link/runtime boundaries
2. make the default path cross-platform, Ninja-only, and no-shell
3. keep headless shell as the default validation host
4. keep shell lanes explicit opt-in
5. continue shell decomposition only after the build graph stops requiring CEF

## Non-Negotiable Rules

1. `engine/*` public headers must not include CEF headers or expose CEF types.
2. CEF may only exist in shell-specific targets, adapters, subprocess code, and CEF-only tests.
3. Core targets must configure and build without fetched CEF.
4. Headless shell is a real minimal shell host, not a directory full of TODOs.
5. CI must keep a default no-CEF validation lane after the split.
6. New code must not recreate monolithic mixed targets after decoupling lands.

## Active Execution Phases

### AUTO-DECOUPLE-0

- scan the real build graph
- record compile-time, link-time, and runtime CEF coupling
- document which selfchecks are core/headless candidates vs CEF-bound
- update `state.md` and remediation docs before code movement

### AUTO-DECOUPLE-1

- introduce a CEF-free shell API layer
- start with window/file/devtools/external-open/browser abstractions
- keep the interface vocabulary minimal and tied to current needs
- current landing:
  - `engine/shell_api/*` exists
  - the devtools seam now routes through `shell_api::IDevtoolsHost`
  - browser surface and shared CEF value conversion remain for the next slice

### AUTO-DECOUPLE-2

- move CEF implementations behind shell adapters
- stop exposing CEF types from shared or core-adjacent public headers
- consolidate actual CEF shell code under `shells/cef-shell`
- current landing:
  - `shells/cef-shell/cef_browser_surface.*` and `shells/cef-shell/cef_json.*` now exist
  - `engine/app/live_browser_manager.h` is now CEF-free
  - `engine/util/json.h` is now CEF-free

### AUTO-DECOUPLE-3

- add a real `shells/headless-shell`
- provide minimal usable host implementations for runner/selfcheck/core testing
- move non-CEF validations to that path first
- current landing:
  - `shells/headless-shell/*` now exists
  - `--headless-shell-selfcheck` now passes
  - headless is real code, but not yet its own no-CEF target

### AUTO-DECOUPLE-4

- split top-level CMake into core libraries plus optional shell targets
- make CEF optional at configure/build time
- keep usage requirements attached to the correct targets
- current landing:
  - `AW_BUILD_CEF_SHELL` now defaults OFF
  - no-CEF configure/build now works in `out/build-core`
  - `IntegritellentRunnerCore` is the first default no-CEF executable

### AUTO-DECOUPLE-5

- split runner/selfchecks/scripts into:
  - core/headless default path
  - CEF integration path
- ensure core validation works without fetching CEF
- current landing:
  - scripts now default to the core/headless runner path
  - the migrated core selfcheck batch now runs on `IntegritellentRunnerCore`
  - storage GC is now part of that no-CEF batch
  - env isolation is now part of that no-CEF batch

### AUTO-DECOUPLE-6

- split GitHub Actions into:
  - default core/headless workflow
  - conditional CEF shell workflow
- add build-graph and CEF-leak gates
- current landing:
  - `.github/workflows/core-headless.yml` now runs the default no-CEF lane
  - `.github/workflows/e2e.yml` is now a conditional CEF lane
  - optional CEF targets now link more shared core/support libraries instead of recompiling as much duplicated code
  - optional CEF app/runner now route more of their shared shell support through `integri_cef_shared`

### AUTO-DECOUPLE-X1

- formalize the official default path as:
  - cross-platform
  - Ninja-only
  - no-shell by default
  - headless/core first
- keep shell lanes opt-in

### AUTO-DECOUPLE-X2

- remove Visual Studio generator as an official configure path
- keep `CMakePresets.json` Ninja-only
- standardize around:
  - `ninja-debug`
  - `ninja-release`
  - `ninja-debug-cef`
  - `ninja-release-cef`

### AUTO-DECOUPLE-X3

- keep `scripts/configure.ps1`, `scripts/build.ps1`, `scripts/test.ps1`, `scripts/selfcheck.ps1`, and `scripts/workflow.ps1` as thin wrappers over preset commands only
- default to `out/build-core`
- require explicit opt-in for shell builds such as `out/build-cef`

### AUTO-DECOUPLE-X4

- keep `.github/workflows/core-headless.yml` as the default lane
- run it as a Windows / macOS / Linux matrix
- keep `.github/workflows/e2e.yml` shell-specific and opt-in

### AUTO-DECOUPLE-X5

- land `shells/swift-shell/` as the Apple-native shell bootstrap
- keep it opt-in, Apple-only, and subordinate to the world-kernel-first line
- provide a real SwiftPM package, module skeleton, and build-lane entry point without making it default

### AUTO-DECOUPLE-X6

- remove old docs that still describe Visual Studio, default CEF, or single-platform defaults as official
- keep build-graph and shell-boundary docs aligned with the actual code and workflows

### AUTO-DECOUPLE-X7

- add a source-of-truth path ownership contract
- retire `src/*` as an active ownership root and remove it from fallback build-graph assumptions
- move shell-specific code into `shells/*`
- move kernel/business logic toward `engine/*`

## Existing Refactor Work That Remains Valid

The following earlier AUTO work remains valid and should not be undone:

- formal capability descriptors
- policy decision and policy subject descriptors
- normalized plugin descriptors and registries
- shared discovery reporting
- typed command/query/event helper paths
- shrinking `App.tsx`
- shrinking `ipc_capability_handler.cc`
- English source-of-truth contract and architecture docs

Those changes reduce semantic coupling.
The current decoupling phase now targets compile and link boundaries.

## Required CI Evolution

Each decoupling step should extend gates, not defer them:

- ban CEF includes in `engine/*`
- ban raw CEF types in `engine/*` and contract/public headers
- no-CEF configure smoke check
- no-CEF core/headless build smoke check
- headless shell smoke check
- CEF shell builds only when explicitly enabled
- build-graph consistency check

## Definition Of Done For This Decoupling Line

- core libraries build without fetched CEF
- CEF is optional and isolated behind shell adapters
- headless shell exists and runs a meaningful selfcheck subset
- runner has a core/headless lane that does not link CEF
- CI defaults to that core/headless lane
- adding new engine/runtime code no longer requires the CEF binary distribution
