# Spec To Code Mapping

This file maps the active architecture and contract documents to the current codebase, with special focus on build-graph decoupling and shell-boundary enforcement.

## Source Of Truth Inputs

- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/world-service-evolution.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`
- `docs/architecture/build-graph-decoupling.md`

If this file conflicts with older remediation notes or historical reviews, the files above win.

## Current Priority Override

The immediate priority is build-graph decoupling:

1. make core code build without fetched CEF
2. introduce and consume a CEF-free shell API
3. move CEF-specific code behind shell adapters
4. add a real headless shell/test host
5. split CI into core/headless vs CEF shell lanes

## Build Graph Coupling Map

### Compile-Time Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| CEF required at configure time | `CMakeLists.txt`, `cmake/FindCEF.cmake`, `scripts/configure.ps1` | Configure fails when CEF is absent, so core work cannot proceed without fetched CEF | Make CEF optional and move it behind explicit build options |
| Engine/core and shell sources compiled into the same targets | `CMakeLists.txt` | `Integritellent` and `IntegritellentRunner` still compile engine, storage, runtime, CEF handlers, and Win32 shell sources together | Split into target-based core libraries plus optional shell targets |
| Runner core and CEF harness still mixed | `src/runner/main.cc`, `CMakeLists.txt` | Core-only selfchecks still require a CEF-linked runner binary | Split runner core from CEF-only integration host code |
| Shell host header still lives in old location | `src/app/win/main_window.h` | MainWindow is still a Win32+CEF shell host contract in `src/app` instead of an isolated shell target | Continue shrinking it behind shell-api and move the owning implementation into shell-only target structure |

### Compile-Time Wins Already Landed

These previous coupling points are now resolved or materially reduced:

- `src/app/live_browser_manager.h`
  - now CEF-free
  - now expressed in terms of `IBrowserSurface`, `IDevtoolsHost`, and `Rect`
- `src/util/json.h`
  - now CEF-free
  - CEF value conversion moved to `shells/cef-shell/cef_json.*`
- `src/app/offline_cache_manager.cc`
- `src/integrations/snapshotter.cc`
- `src/app/cef/ipc_live_browser_handler.cc`
- `src/app/cef/ipc_router.cc`
  - now consume the live/devtools seam through shell-api instead of directly carrying `DevToolsClient`

### Link-Time Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| App hard-links CEF | `CMakeLists.txt` target `Integritellent` | Core logic cannot be linked independently from `libcef_dll_wrapper` and `libcef_lib` | Create `integri_cef_shell` or equivalent separate target |
| Runner hard-links CEF | `CMakeLists.txt` target `IntegritellentRunner` | Core selfchecks and registry/policy/storage validation still cannot run on a no-CEF binary | Create `integri_runner_core` and optional CEF integration runner/host |
| Shared wrapper include/link requirements sit on monolithic executables | `CMakeLists.txt` | CEF usage requirements are still attached to the whole executables rather than to shell-only adapter libraries | Push CEF includes and links down to shell-only targets |

### Runtime Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| CEF resources always copied after build | `CMakeLists.txt` post-build commands | Even future core-only binaries would inherit CEF runtime packaging logic | Attach resource sync only to optional CEF shell/subprocess targets |
| CI always fetches CEF | `.github/workflows/e2e.yml` | No default no-CEF core lane exists | Split into core/headless default workflow and conditional CEF workflow |
| Configure/build scripts always assume CEF | `scripts/configure.ps1`, `scripts/build.ps1` | Local developers still cannot configure/build a core-only path without fetched CEF first | Add a no-CEF configure path and a core-target build path |

## Public Header Leakage Inventory

### Resolved In This Step

- `src/app/live_browser_manager.h`
  - no longer includes CEF
- `src/util/json.h`
  - no longer includes CEF

### Still Active

- `src/app/win/main_window.h`
  - includes Win32 and CEF host types
  - acceptable only as shell-specific code, not as a future shared boundary
- `src/bridge/devtools_client.h`
  - remains a CEF implementation header
  - now sits behind `shell_api::IDevtoolsHost` for migrated call paths

`engine/*` still does not expose raw CEF includes in its public headers, which is good.

## Shell Reality Check

The shell directories are no longer all placeholders.

Current status:

- `shells/cef-shell/`
  - now contains real adapter code:
    - `cef_browser_surface.h/.cc`
    - `cef_json.h/.cc`
- `shells/web-shell/`
  - still placeholder
- `shells/unity-shell/`
  - still placeholder

The build graph still needs to catch up with this source layout.

## Runner / Selfcheck Decoupling Map

### Best Early Headless Candidates

- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`
- `--collab-selfcheck`
- `--agent-audit-selfcheck`
- `--storage-gc-selfcheck`
- `--snapshot-selfcheck`
- `--share-selfcheck`
- `--workspace-selfcheck`
- `--node-migration-selfcheck`
- `--env-isolation-selfcheck`
- `--indexer-selfcheck`

### Still CEF-Bound

- `--livepane-selfcheck`
- `--native-lifecycle-selfcheck`
- `--ui-ops-selfcheck`
- `--ui-freeze-selfcheck`
- `--single-instance-selfcheck`
- native bridge browser harness paths in `src/runner/main.cc`

## Active File-Level Conflicts

| Area | Current conflict files | Mandatory code move |
| --- | --- | --- |
| Configure-time coupling | `CMakeLists.txt`, `cmake/FindCEF.cmake`, `scripts/configure.ps1` | Make CEF optional and allow a core/headless configure path when CEF is absent |
| Mixed compile targets | `CMakeLists.txt` | Break monolithic app/runner source lists into core libraries plus shell-specific executables |
| Remaining shell host leakage | `src/app/win/main_window.h`, `src/bridge/devtools_client.h` | Keep moving shell-specific host implementation details out of shared or core-adjacent headers |
| Headless shell missing | `shells/headless-shell/` | Add a real minimal shell host for no-CEF runner and contract validation |
| Runner split absent | `src/runner/main.cc`, `CMakeLists.txt` | Partition CEF-bound harness code from core/headless selfcheck code |
| CI hard-requires CEF | `.github/workflows/e2e.yml` | Split workflows and make core/headless the default lane |

## Immediate Next Code Moves

1. Commit the adapter migration.
2. Add `shells/headless-shell/*`.
3. Split top-level CMake into core/headless vs optional CEF shell targets.
4. Move runner selfchecks onto the new no-CEF default lane wherever they do not require a real browser host.
