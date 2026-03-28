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
- `docs/architecture/headless-shell.md`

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
| Engine/core and shell sources compiled into the same targets | `CMakeLists.txt` | `Integritellent` and `IntegritellentRunner` still compile engine, storage, runtime, CEF shell, and headless shell sources together | Split into target-based core libraries plus optional shell targets |
| Runner core and CEF harness still mixed | `src/runner/main.cc`, `CMakeLists.txt` | Core-only selfchecks still require a CEF-linked runner binary | Split runner core from CEF-only integration host code |
| Shell host header still lives in old location | `src/app/win/main_window.h` | MainWindow remains a Win32+CEF shell host contract in `src/app` instead of an isolated shell target | Continue shrinking it behind shell-api and move the owning implementation into shell-only target structure |

### Compile-Time Wins Already Landed

- `src/app/live_browser_manager.h`
  - now CEF-free
  - expressed in terms of `IBrowserSurface`, `IDevtoolsHost`, and `Rect`
- `src/util/json.h`
  - now CEF-free
  - CEF value conversion moved to `shells/cef-shell/cef_json.*`
- `shells/cef-shell/cef_browser_surface.*`
  - now owns the browser-surface adapter
- `shells/headless-shell/*`
  - now owns a real minimal headless shell implementation

### Link-Time Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| App hard-links CEF | `CMakeLists.txt` target `Integritellent` | Core logic cannot be linked independently from `libcef_dll_wrapper` and `libcef_lib` | Create `integri_cef_shell` or equivalent separate target |
| Runner hard-links CEF | `CMakeLists.txt` target `IntegritellentRunner` | Core selfchecks and registry/policy/storage validation still cannot run on a no-CEF binary | Create `integri_runner_core` and optional CEF integration runner/host |
| Headless shell currently piggybacks on monolithic targets | `CMakeLists.txt` | Headless shell is present, but it still does not prove no-CEF link independence | Give headless its own target and a core/headless runner path |

### Runtime Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| CEF resources always copied after build | `CMakeLists.txt` post-build commands | Even future core-only binaries would inherit CEF runtime packaging logic | Attach resource sync only to optional CEF shell/subprocess targets |
| CI always fetches CEF | `.github/workflows/e2e.yml` | No default no-CEF core lane exists | Split into core/headless default workflow and conditional CEF workflow |
| Configure/build scripts always assume CEF | `scripts/configure.ps1`, `scripts/build.ps1` | Local developers still cannot configure/build a core-only path without fetched CEF first | Add a no-CEF configure path and a core-target build path |

## Shell Reality Check

Current shell status:

- `shells/cef-shell/`
  - real adapter code exists
- `shells/headless-shell/`
  - real minimal shell code exists
  - `--headless-shell-selfcheck` passes
- `shells/web-shell/`
  - placeholder
- `shells/unity-shell/`
  - placeholder

The remaining gap is build-graph separation, not absence of shell implementations.

## Runner / Selfcheck Decoupling Map

### Best Early No-CEF Candidates

- `--headless-shell-selfcheck`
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
| Headless shell target missing | `CMakeLists.txt` | Headless code exists but still lacks its own standalone target |
| Runner split absent | `src/runner/main.cc`, `CMakeLists.txt` | Partition CEF-bound harness code from core/headless selfcheck code |
| CI hard-requires CEF | `.github/workflows/e2e.yml` | Split workflows and make core/headless the default lane |

## Immediate Next Code Moves

1. Commit the headless shell landing.
2. Split top-level CMake into core/headless vs optional CEF shell targets.
3. Move runner selfchecks onto the new no-CEF default lane wherever they do not require a real browser host.
