# Build Graph Decoupling

**Status**: Active draft
**Source of Truth**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

If this document conflicts with older remediation notes or historical review snapshots, this document wins for build-graph and shell-boundary decisions.

## 1. Purpose

Integritellent already has a meaningful semantic split in the repository:

- `engine/contracts/*`
- `engine/policy/*`
- `engine/runtime/*`
- `src/integrations/*`
- `src/store/*`

But the current build graph still treats CEF as a hard prerequisite and still compiles core code together with CEF and Win32 shell code.

That blocks:

- core development without fetched CEF
- headless validation
- future shell work
- CI lanes that should validate world-kernel, contracts, policy, runtime, storage, and sync independently from the reference shell

This document defines the build-graph split required to fix that.

## 2. Current State

### 2.1 Configure-Time Coupling

The repository currently hard-requires CEF during configure:

- `CMakeLists.txt` errors if `third_party/cef/include/cef_version.h` is missing
- `find_package(CEF REQUIRED)` is unconditional
- `cmake/FindCEF.cmake` also hard-fails when CEF is absent
- `scripts/configure.ps1` throws before configure if CEF is missing

This means the repository does not currently have a valid no-CEF configure path.

### 2.2 Compile-Time Coupling

The main targets are still monolithic source aggregates:

- `Integritellent`
- `IntegritellentRunner`

Both targets currently compile a mixture of:

- engine contracts/policy/runtime
- store and integration code
- CEF IPC handlers and bridge code
- Win32 host code or runner CEF harness code

The result is that core code may be semantically separate, but it is not build-graph separate.

### 2.3 Link-Time Coupling

Both main executables currently link:

- `libcef_dll_wrapper`
- `libcef_lib`
- `${CEF_STANDARD_LIBS}`

This means:

- core selfchecks cannot be built as a CEF-free executable
- future shells cannot reuse the current core graph without inheriting the CEF linkage pattern

### 2.4 Runtime Coupling

After build, both executables always receive CEF binaries/resources through post-build copy steps.

CI also assumes this runtime shape:

- fetch CEF
- configure with CEF
- build CEF-linked binaries
- run all selfchecks through those binaries

There is no default core/headless runtime path yet.

## 3. Allowed vs Forbidden Dependencies

### 3.1 Forbidden In Core/Public Layers

The following are forbidden in `engine/*` public headers and contract-facing public interfaces:

- `cef_*` includes
- `CefRefPtr`
- `CefBrowser`
- `CefClient`
- `CefApp`
- other raw CEF enums or structs

The same rule applies to shared contracts that future shells must consume.

### 3.2 Allowed In Shell-Specific Layers

CEF may appear only in:

- `shells/cef-shell/*`
- CEF subprocess code
- CEF adapter/bridge code
- CEF-only integration tests

Win32 host code that exists only to serve the CEF shell may remain there too, but it should stop leaking shell-specific types into shared headers.

## 4. Required Target Model

The repository should move toward a target graph shaped like:

- `integri_contracts`
- `integri_policy`
- `integri_runtime`
- `integri_storage`
- `integri_audit`
- `integri_sync`
- `integri_shell_api`
- `integri_headless_shell`
- `integri_runner_core`
- `integri_cef_shell`
- `integri_cef_subprocess`

Not every one of these needs to appear in the first decoupling commit.
But the graph must move in this direction, and new work should reinforce that direction instead of expanding the current monolith.

## 5. Shell API Rule

Kernel/runtime code may require host services.
That is acceptable.

It must express those needs through a CEF-free shell API, not through direct CEF types.

The initial interface set should stay narrow and practical, for example:

- `IWindowHost`
- `IFilePicker`
- `IExternalOpen`
- `IDevtoolsHost`
- `IBrowserSurface`
- `IShellServices` if aggregation is useful

These interfaces must describe behavior, not CEF objects.

## 6. Headless Shell Rule

Headless shell is not a placeholder.
It is the minimal host that lets core and runner logic continue without CEF.

It should provide at least:

- a fake or in-memory window host
- a deterministic file picker stub
- a deterministic external-open stub
- a browser-surface placeholder that exercises orchestration without requiring a browser engine
- a minimal event loop or synchronous host model suitable for runner/selfchecks

The headless shell exists to preserve real validation, not to hide missing work behind empty stubs.

## 7. Runner Split Rule

`src/runner/main.cc` currently mixes:

- contract/runtime/storage selfchecks
- CEF/browser lifecycle selfchecks
- browser harness code
- render-process/native bridge test harness code

This must split into:

- core/headless selfchecks that build without CEF
- CEF-only integration selfchecks that remain in a shell lane

### 7.1 First Headless Candidates

The highest-value early candidates are:

- capability registry
- policy decision
- plugin normalization
- world state
- world events
- collab contract logic
- storage governance
- snapshot/share logic that does not require a real browser engine

### 7.2 CEF-Only Candidates

These remain CEF-bound:

- live pane browser lifecycle
- native lifecycle/browser host checks
- native bridge browser harness checks
- single-instance behaviors that depend on the current shell runtime

## 8. CI Rule

CI must split into two main lines:

### 8.1 Default Core/Headless Line

This line must:

- not fetch CEF by default
- configure successfully without CEF
- build core/headless targets
- run the migrated selfcheck subset
- enforce no-CEF header and target-boundary gates

### 8.2 Conditional CEF Line

This line may:

- fetch CEF
- build `integri_cef_shell`
- run browser/request-context/devtools/live-pane integration checks
- upload shell-specific failure artifacts

## 9. Current Concrete Coupling Hotspots

The most immediate technical hotspots are:

- `CMakeLists.txt`
  - unconditional CEF discovery
  - unconditional CEF wrapper target inclusion
  - monolithic source lists
- `cmake/FindCEF.cmake`
  - unconditional failure when CEF is absent
- `scripts/configure.ps1`
  - unconditional CEF presence check
- `.github/workflows/e2e.yml`
  - unconditional CEF fetch/build path
- `src/util/json.h`
  - shared utility header exposing CEF value types
- `src/app/live_browser_manager.h`
  - reusable manager header exposing browser/devtools CEF types
- `src/bridge/devtools_client.h`
  - CEF bridge header visible outside shell-only code
- `src/runner/main.cc`
  - mixed core and CEF harness implementation

## 10. Documentation Policy

This file is the technical source of truth for build-graph and shell decoupling.

Other docs should reference it instead of restating the same build-graph rules in parallel prose:

- `docs/remediation/spec-to-code-mapping.md`
- `docs/remediation/refactor-roadmap.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`

If future implementation changes move the real shell code under `shells/cef-shell` and add `shells/headless-shell`, this document should be updated in the same commit window as the code and CMake changes.
