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

This document defines the build-graph split required to fix that.

## 2. Current Progress Marker

The shell boundary is no longer only a document-level plan.
The following pieces are now real code:

- `engine/shell_api/*`
  - `geometry.h`
  - `devtools_host.h`
  - `browser_surface.h`
  - `window_host.h`
  - `file_picker.h`
  - `external_open.h`
  - `shell_services.h`
- `shells/cef-shell/*`
  - `cef_browser_surface.h/.cc`
  - `cef_json.h/.cc`
- `shells/headless-shell/*`
  - `headless_browser_surface.h/.cc`
  - `headless_live_browser_host.h/.cc`
  - `headless_shell_services.h/.cc`

The most important public-header wins in this step are:

- `src/app/live_browser_manager.h`
  - now CEF-free
  - now depends on `IBrowserSurface`, `IDevtoolsHost`, and `Rect`
- `src/util/json.h`
  - now CEF-free
  - now only exposes generic JSON parsing

This means the repository has started to convert semantic shell boundaries into compile-time boundaries.
The build graph still needs to split these sources into independent targets.

## 3. Current State

### 3.1 Configure-Time Coupling

The repository still hard-requires CEF during configure:

- `CMakeLists.txt` errors if `third_party/cef/include/cef_version.h` is missing
- `find_package(CEF REQUIRED)` is unconditional
- `cmake/FindCEF.cmake` also hard-fails when CEF is absent
- `scripts/configure.ps1` throws before configure if CEF is missing

### 3.2 Compile-Time Coupling

The main targets are still monolithic source aggregates:

- `Integritellent`
- `IntegritellentRunner`

Both targets still compile a mixture of:

- engine contracts/policy/runtime
- store and integration code
- CEF IPC handlers and bridge code
- Win32 host code or runner CEF harness code

However, the shared-header situation is better than before:

- `LiveBrowserManager` is now expressed in shell-api terms
- CEF value conversion now lives in `shells/cef-shell/cef_json.*`
- browser-surface adaptation now lives in `shells/cef-shell/cef_browser_surface.*`

### 3.3 Link-Time Coupling

Both main executables still link:

- `libcef_dll_wrapper`
- `libcef_lib`
- `${CEF_STANDARD_LIBS}`

That is still the main link-time barrier that prevents a no-CEF core lane.

### 3.4 Runtime Coupling

After build, both executables still receive CEF binaries/resources through post-build copy steps.

CI also still assumes this runtime shape:

- fetch CEF
- configure with CEF
- build CEF-linked binaries
- run all selfchecks through those binaries

## 4. Allowed vs Forbidden Dependencies

### 4.1 Forbidden In Core/Public Layers

The following are forbidden in `engine/*` public headers and contract-facing public interfaces:

- `cef_*` includes
- `CefRefPtr`
- `CefBrowser`
- `CefClient`
- `CefApp`
- other raw CEF enums or structs

### 4.2 Allowed In Shell-Specific Layers

CEF may appear only in:

- `shells/cef-shell/*`
- CEF subprocess code
- CEF adapter/bridge code
- CEF-only integration tests

Current repository status against this rule:

- `shells/cef-shell/*` is now real and no longer only a placeholder
- `src/bridge/devtools_client.h` is still a CEF implementation header and should continue moving toward shell-only ownership
- `src/app/win/main_window.h` still mixes Win32/CEF host responsibilities inside `src/app`

## 5. Required Target Model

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

## 6. Shell API Rule

Kernel/runtime code may require host services.
That is acceptable.

It must express those needs through a CEF-free shell API, not through direct CEF types.

The current repository now satisfies that rule for:

- devtools host access
- live browser surface access
- live browser bounds transport

It does not yet satisfy it for the full host graph because:

- `MainWindow` is still shell-specific host code living in the old location
- file picker / external open / window host are declared but not yet broadly adopted

## 7. Headless Shell Rule

Headless shell now exists in source and runner validation.
It is not yet a standalone no-CEF target.

It should provide at least:

- a fake or in-memory window host
- a deterministic file picker stub
- a deterministic external-open stub
- a browser-surface placeholder that exercises orchestration without requiring a browser engine
- a minimal event loop or synchronous host model suitable for runner/selfchecks

## 8. Runner Split Rule

`src/runner/main.cc` still mixes:

- contract/runtime/storage selfchecks
- CEF/browser lifecycle selfchecks
- browser harness code
- render-process/native bridge test harness code

The current adapter step improved the boundary, but it did not yet split the runner target.

The main immediate candidate split remains:

- core/headless selfchecks:
  - capability registry
  - policy decision
  - plugin normalization
  - world state
  - world events
  - collab logic
  - storage governance
- CEF-only selfchecks:
  - live pane browser lifecycle
  - native lifecycle/browser host checks
  - native bridge browser harness checks
  - single-instance shell behavior

## 9. CI Rule

CI must still split into two main lines:

### 9.1 Default Core/Headless Line

- no fetched CEF by default
- configure successfully without CEF
- build core/headless targets
- run migrated selfchecks
- enforce no-CEF header and target-boundary gates

### 9.2 Conditional CEF Line

- fetch CEF
- build the CEF shell
- run browser/request-context/devtools/live-pane integration checks
- upload shell-specific failure artifacts

## 10. Current Concrete Coupling Hotspots

The most immediate technical hotspots are now:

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
- `src/app/win/main_window.h`
  - still a shell-specific host header in the old location
- `src/bridge/devtools_client.h`
  - still a CEF implementation header
- `src/runner/main.cc`
  - still the mixed core + CEF runner
- `CMakeLists.txt`
  - still compiles both CEF shell and headless shell into the same monolithic targets instead of giving headless its own target

## 11. Documentation Policy

This file is the technical source of truth for build-graph and shell decoupling.

Other docs should reference it instead of restating the same build-graph rules in parallel prose:

- `docs/remediation/spec-to-code-mapping.md`
- `docs/remediation/refactor-roadmap.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`
