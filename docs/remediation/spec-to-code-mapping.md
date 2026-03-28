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
2. introduce and use a CEF-free shell API
3. move CEF-specific code behind shell adapters
4. add a real headless shell/test host
5. split CI into core/headless vs CEF shell lanes

This priority overrides older roadmap wording that placed UI decomposition ahead of build-graph separation.

## Build Graph Coupling Map

### Compile-Time Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| CEF required at configure time | `CMakeLists.txt`, `cmake/FindCEF.cmake`, `scripts/configure.ps1` | Configure fails when `third_party/cef` is absent, so core work cannot proceed without fetched CEF | Make CEF optional and move it behind `AW_BUILD_CEF_SHELL` / `AW_FETCH_CEF` style switches |
| Engine/core and shell sources compiled into the same targets | `CMakeLists.txt` | `Integritellent` and `IntegritellentRunner` compile engine, storage, runtime, CEF handlers, and Win32 shell sources together | Split into target-based core libraries plus optional shell targets |
| Shared utility header leaks CEF value types | `src/util/json.h` | A generic utility header exports `CefRefPtr<CefValue>` in a non-shell namespace | Split generic JSON helpers from CEF conversion helpers |
| Live browser contract leaks CEF browser types | `src/app/live_browser_manager.h` | The devtools seam is abstracted now, but the manager header still exposes `CefBrowser` and `CefRect` directly | Replace the remaining browser/geometry surface with shell-api interfaces and shell-only adapter types |
| Shared bridge header still owns CEF devtools implementation | `src/bridge/devtools_client.h` | Shared call paths now see `shell_api::IDevtoolsHost`, but the implementation still lives in shared bridge code | Move the CEF implementation into shell-only adapter code |
| Runner compiles CEF harness alongside pure logic selfchecks | `src/runner/main.cc`, `CMakeLists.txt` | Core-only selfchecks cannot be built without CEF because they live in the same CEF-linked binary | Split runner core from CEF-only selfcheck host code |

### Link-Time Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| App hard-links CEF | `CMakeLists.txt` target `Integritellent` | Core logic cannot be linked independently from `libcef_dll_wrapper` and `libcef_lib` | Create `integri_cef_shell` or equivalent separate target |
| Runner hard-links CEF | `CMakeLists.txt` target `IntegritellentRunner` | Core selfchecks and registry/policy/storage validation cannot run on a no-CEF binary | Create `integri_runner_core` and optional CEF integration runner/host |
| Shared wrapper include path forced onto core executables | `CMakeLists.txt` target include dirs | CEF usage requirements are attached to the full executables rather than to shell-specific adapter libraries | Push CEF includes and link requirements down to shell-only targets |

### Runtime Coupling

| Coupling point | Current files | Why it violates the target state | Required move |
| --- | --- | --- | --- |
| CEF resources always copied after build | `CMakeLists.txt` post-build commands | Even core-only binaries inherit CEF runtime packaging logic | Attach resource sync only to the optional CEF shell/subprocess targets |
| CI always fetches CEF | `.github/workflows/e2e.yml` | No default no-CEF core lane exists | Split into core/headless default workflow and conditional CEF workflow |
| Configure/build scripts always assume CEF | `scripts/configure.ps1`, `scripts/build.ps1` | Local developers cannot configure/build core-only targets without fetching CEF first | Add a no-CEF default configure path and only require CEF when the CEF shell is explicitly enabled |

## Public Header Leakage Inventory

These are the current non-engine public headers that still drag CEF types outside shell-only code:

- `src/util/json.h`
  - includes `include/cef_values.h`
  - exports `JsonToCefValue(...)` and `CefValueToJson(...)`
- `src/app/live_browser_manager.h`
  - includes `include/cef_browser.h`
  - exposes `LiveBrowserHost` in terms of `CefBrowser` and `CefRect`
  - devtools exposure has already moved to `shell_api::IDevtoolsHost`
- `src/bridge/devtools_client.h`
  - includes `cef_browser.h`, `cef_devtools_message_observer.h`, and `cef_registration.h`
  - now sits behind `shell_api::IDevtoolsHost` for migrated call paths
  - should become CEF-shell-only implementation detail

`engine/*` does not currently expose raw CEF includes in its public headers, which is good, but the build graph still prevents engine from compiling independently.

## Shell Placeholder Reality Check

The repository already has placeholder directories:

- `shells/cef-shell/`
- `shells/web-shell/`
- `shells/unity-shell/`

However, real shell code still lives under:

- `src/app/cef/*`
- `src/app/win/*`

This means the architectural naming is ahead of the actual build graph.
The decoupling track must move real shell adapters and targets into `shells/cef-shell` and introduce `shells/headless-shell`, rather than leaving `shells/*` as placeholders.

The first concrete shared boundary now exists under `engine/shell_api/*`.

## Runner / Selfcheck Decoupling Map

### Likely Core / Headless Candidates

These selfchecks are primarily contract, storage, policy, registry, or runtime logic and should move first to a no-CEF runner lane:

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

These are not yet no-CEF in practice because `src/runner/main.cc` and the `IntegritellentRunner` target still include/link CEF.

### Definitely CEF-Bound

These paths currently depend on a real CEF browser host, render process glue, or CEF lifecycle semantics:

- `--livepane-selfcheck`
- `--native-lifecycle-selfcheck`
- `--ui-ops-selfcheck`
- `--ui-freeze-selfcheck`
- `--single-instance-selfcheck`
- native bridge dispatch browser harness paths inside `src/runner/main.cc`

These should remain in a shell/integration lane after the runner split.

## Active File-Level Conflicts

| Area | Current conflict files | Mandatory code move |
| --- | --- | --- |
| Configure-time coupling | `CMakeLists.txt`, `cmake/FindCEF.cmake`, `scripts/configure.ps1` | Make CEF optional and allow a core/headless configure path when CEF is absent |
| Mixed compile targets | `CMakeLists.txt` | Break monolithic app/runner source lists into core libraries plus shell-specific executables |
| Utility/header leakage | `src/util/json.h`, `src/app/live_browser_manager.h`, `src/bridge/devtools_client.h` | Replace public CEF types with shell-api interfaces or move CEF-only helpers behind shell targets |
| Partial shell-api boundary | `engine/shell_api/*`, `src/app/live_browser_manager.h`, `src/util/json.h`, `src/bridge/devtools_client.h` | The devtools seam is abstracted, but browser surface and CEF value conversion still leak into shared code | Continue migrating browser/value-conversion/file/window seams behind `engine/shell_api/*` and shell-only adapters |
| Missing headless host | `shells/headless-shell/` does not exist | Add a real minimal shell host for no-CEF runner and contract validation |
| Runner split absent | `src/runner/main.cc`, `CMakeLists.txt` | Partition CEF-bound harness code from core/headless selfcheck code |
| CI hard-requires CEF | `.github/workflows/e2e.yml` | Split workflows and make core/headless the default lane |

## Immediate Next Code Moves

1. Commit the first shell-api seam landing.
2. Continue landing the CEF-free shell API with at least:
   - `IWindowHost`
   - `IFilePicker`
   - `IExternalOpen`
   - `IDevtoolsHost`
   - `IBrowserSurface`
   - `IShellServices` if aggregation is needed
3. Move the next public CEF leakage points behind that boundary:
   - `src/util/json.h`
   - `src/app/live_browser_manager.h`
   - `src/bridge/devtools_client.h`
4. Add a headless shell implementation and then split the top-level CMake graph accordingly.
