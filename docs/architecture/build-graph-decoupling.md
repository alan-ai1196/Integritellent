# Build Graph Decoupling

**Status**: Active
**Source of Truth**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/path-ownership.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

If this document conflicts with older remediation notes or historical review snapshots, this document wins for build-graph and shell-boundary decisions.

## 1. Purpose

Integritellent already has a meaningful semantic split in the repository:

- `engine/contracts/*`
- `engine/policy/*`
- `engine/runtime/*`
- `engine/integrations/*`
- `engine/store/*`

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
  - `task_runner.h`
  - `shell_services.h`
- `shells/cef-shell/*`
  - `cef_browser_surface.h/.cc`
  - `cef_json.h/.cc`
  - `cef_task_runner.h/.cc`
  - `offline_cache_manager.h/.cc`
  - `snapshotter.h/.cc`
- `shells/headless-shell/*`
  - `headless_browser_surface.h/.cc`
  - `headless_live_browser_host.h/.cc`
  - `headless_task_runner.h/.cc`
  - `headless_shell_services.h/.cc`

The most important public-header wins in this step are:

- `engine/app/live_browser_manager.h`
  - now CEF-free
  - now depends on `IBrowserSurface`, `IDevtoolsHost`, and `Rect`
- `engine/util/json.h`
  - now CEF-free
  - now only exposes generic JSON parsing

This means the repository has started to convert semantic shell boundaries into compile-time boundaries.
Additional portability wins already landed on the same line:

- hashing/crypto-sensitive utility paths now use `libsodium` instead of Windows-only `bcrypt`
- storage-governance deletion now uses cross-platform permanent delete semantics rather than Win32 recycle-bin APIs
- `engine/util/build_info.cc` now reads the CEF version from generated build metadata instead of including `cef_version.h` directly from a shared util path
- `engine/util/*` now owns the shell-free utility layer that no longer belongs in `src/util/*`
- `engine/audit/action_log.*` now owns the append-only audit log implementation that no longer belongs in `src/audit/*`
- `engine/store/*` now owns the shell-free storage layer that no longer belongs in `src/store/*`
- `engine/util/archive_zip.*` now provides the cross-platform ZIP/archive helper used by shell-owned share/support flows, replacing direct CEF zip reader/writer calls
- `engine/util/archive_zip.*` now also serves the shell-on `share-selfcheck` ZIP inspection path, so share validation no longer depends on `CefZipReader`
- `tools/runner-common/runner_support.*` now owns shared run-root/APPDATA/SQLite runner helpers that no longer need to stay embedded in `shells/cef-shell/runner_main.cc`
- `tools/runner-common/selfcheck_projection_support.*` now owns the shared property/pane-projection helpers consumed by share, snapshot, and node-migration selfchecks instead of leaving them buried in `shells/cef-shell/runner_main.cc`
- `tools/runner-common/share_selfcheck_support.*` now owns the shared URL/manifest/ZIP/SQLite validation helpers used by `share-selfcheck` instead of leaving them buried in `shells/cef-shell/runner_main.cc`
- `tools/runner-common/share_selfcheck.*` now owns the shell-free `share-selfcheck` body and `IntegritellentRunnerCore` can execute it on the default core lane
- `tools/runner-common/snapshot_selfcheck_support.*` now owns the shared payload/log/validation helpers used by `snapshot-selfcheck` instead of leaving them buried in `shells/cef-shell/runner_main.cc`
- `tools/runner-common/snapshot_selfcheck.*` now owns the shell-free `snapshot-selfcheck` body and `IntegritellentRunnerCore` can execute it on the default core lane
- `shells/cef-shell/runner_selfcheck_support.*` now owns the reusable CEF-runner selfcheck utility layer for isolated run roots, APPDATA overrides, CEF settings bootstrap, file URL conversion, and shell-owned file copy/read/write helpers instead of leaving that support inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/runner_tracked_browser_support.*` now owns the tracked-browser lifecycle, offline preview client, DevTools wait helper, and atomic temp-file writes instead of leaving that browser/devtools support inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/runner_native_bridge_runtime_selfcheck.*` now owns the browser/bootstrap/runtime-dispatch body used by the native-lifecycle selfcheck instead of leaving that browser orchestration inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/native_lifecycle_selfcheck.*` now owns the native-lifecycle shell check body and repo-root source validation instead of leaving that shell-specific verification inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/livepane_selfcheck.*` now owns the live-pane browser harness, client callbacks, and shell-only selfcheck body instead of leaving that browser orchestration inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/quick_resume_selfcheck.*` now owns the quick-resume browser capture, offline preview, and artifact persistence body instead of leaving that browser orchestration inline in `shells/cef-shell/runner_main.cc`
- `shells/cef-shell/runner_main.cc` now also forwards `world-state`, `world-events`, `share`, `snapshot`, and `storage-gc` selfchecks into shared runner-common implementations instead of owning those bodies
- `engine/shell_api/task_runner.h` now defines the shell-neutral post/delay scheduling seam used by shell-owned orchestration instead of embedding `CefPostTask` into transition-layer runtime code
- `engine/runtime/log_event_sink.h` now defines the shell-neutral log-event observer seam consumed by `log_indexer` and implemented by shell-owned snapshot capture
- `engine/integrations/log_indexer.*`, `engine/integrations/log_indexer_service.*`, `engine/integrations/template_share.*`, and `engine/integrations/support_bundle.*` now hold shell-free integration logic that no longer belongs in `src/integrations/*`
- `engine/app/*` now holds most of the shell-free query/command/service support layer that used to live under `src/app/*`
- `engine/bridge/*` now holds the shell-neutral action/snapshot/risk/interactable support layer that no longer belongs in `src/bridge/*`
- `engine/app/ipc_response.*` now carries the core `IpcResponse`/`OkResponse`/`ErrorResponse` contract so pure query/command services no longer need to include CEF callback glue just to express a response type
- `integri_app_support` now owns part of the pure query/command support layer (`event_stream_query`, `agent_state_query`, `ui_settings_query`, `storage_governance_query`, `storage_gc_command`) instead of leaving those sources inside `integri_cef_shared`
- `engine/app/world_state_service.*` now owns the `world.state.query` / `world.action.apply` implementation that used to live inline inside `ipc_router.cc`
- `engine/app/agent_state_query.*` and `engine/app/event_stream_query.*` now live outside `src/app/*`
- `engine/app/ui_settings_query.*`, `engine/app/storage_governance_query.*`, and `engine/app/storage_gc_command.*` now also live outside `src/app/*`
- `engine/app/capability_handler_deps.h` now carries the pure dependency bundle used by capability query/invoke helpers, while `ipc_capability_handler.h` keeps the CEF callback-facing entrypoint
- `engine/app/capability_registry_query.*`, `engine/app/capability_registry_support.*`, `engine/app/plugin_registry_query.*`, `engine/app/plugin_registry_policy_projection.*`, and `engine/app/policy_runtime_support.*` now also live outside `src/app/*`
- `plugin_invoke_capabilities.h` and `sync_capability_invoke.h` now include `engine/app/capability_handler_deps.h` directly instead of pulling `ipc_capability_handler.h` just to see the dependency bundle
- `engine/app/agent_action_command.*`, `engine/app/agent_replay_command.*`, and `engine/app/agent_audit_config_command.*` now also live outside `src/app/*`
- `engine/app/sync_capability_queries.*` now also lives outside `src/app/*`
- `engine/app/ipc_infrastructure_envelope.h` now also lives outside `src/app/*`
- `engine/app/collab_invoke_capabilities.*` and `engine/app/settings_update_capabilities.*` now also live outside `src/app/*`
- `shells/cef-shell/ipc_handler_support.*` now owns the CEF callback/async response glue that used to live under `src/app/cef/*`
- `shells/cef-shell/agent_action_invoke_capability.*`, `shells/cef-shell/async_builtin_capability_*.{cc,h}`, `shells/cef-shell/plugin_invoke_capabilities.*`, and `shells/cef-shell/sync_capability_*` now also sit under shell-owned paths
- `shells/cef-shell/ipc_desktop_graph_handler.*` now owns the CEF callback entrypoint for `world.state.query` / `world.action.apply`, while `engine/app/world_state_service.*` remains the shared implementation
- `shells/cef-shell/ipc_env_handler.*`, `shells/cef-shell/ipc_infrastructure_handler.*`, and `shells/cef-shell/ipc_share_template_handler.*` now also own their CEF callback entrypoints instead of advertising `src/app/cef/*` ownership
- `shells/cef-shell/ipc_snapshot_handler.*`, `shells/cef-shell/ipc_workspace_handler.*`, and `shells/cef-shell/ipc_live_browser_handler.*` now also own their CEF callback entrypoints instead of advertising `src/app/cef/*` ownership
- `shells/cef-shell/ipc_capability_handler.*` now owns the CEF capability entrypoint itself; settings/plugin-storage operations flow through it into `engine/app/settings_update_capabilities.*` (the former `ipc_settings_plugin_storage_handler.*` shell copy was dead and has been deleted)
- `shells/cef-shell/client_app.*`, `shells/cef-shell/client_handler.*`, `shells/cef-shell/ipc_router.*`, `shells/cef-shell/scheme_handler.*`, `shells/cef-shell/message_names.h`, and `shells/cef-shell/native_bridge_injection.h` now also own the remaining browser shell skeleton that used to live under `src/app/cef/*`
- `shells/cef-shell/devtools_client.*` now owns the CEF-only DevTools protocol client instead of leaving that implementation under `src/bridge/*`
- `shells/cef-shell/win/main_window.*` now owns the Win32+CEF host shell instead of leaving that implementation under `src/app/win/*`
- `shells/cef-shell/offline_cache_manager.*` now owns offline browser capture orchestration instead of leaving it under `src/app/*`
- `shells/cef-shell/snapshotter.*` now owns shell-triggered auto-snapshot capture instead of leaving it under the old transition-layer integration path
- `shells/cef-shell/app_main.cc` and `shells/cef-shell/runner_main.cc` now own the shell-on CEF entrypoints instead of leaving them under the generic app/runner roots

The build graph now has an initial split:

- default no-CEF path:
  - `IntegritellentRunnerCore`
  - `integri_*` core libraries
  - `integri_headless_shell`
- optional CEF path:
  - `Integritellent`
  - `IntegritellentRunner`
  - `integri_cef_shared`
  - `integri_cef_adapters`
- retired transition root:
  - `src/*` is no longer part of the active core source globs or include-directory defaults

This is not the final graph, but it is a real default no-CEF build path.

The official default developer path is now:

- cross-platform
- Ninja-only
- no-shell by default
- shell lanes opt-in
- `swift-shell` now exists as an Apple-only opt-in SwiftPM shell lane

The current migrated no-CEF selfcheck set on `IntegritellentRunnerCore` includes:

- `--headless-shell-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--agent-audit-selfcheck`
- `--collab-selfcheck`
- `--storage-gc-selfcheck`
- `--env-isolation-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`
- `--share-selfcheck`
- `--snapshot-selfcheck`

The shell-free runner entrypoint and shared world selfchecks now live under:

- `tools/runner-core/*`
- `tools/runner-common/*`

The legacy `src/app/cef/*` path is no longer an active ownership layer.
It has been reduced away in favor of `shells/cef-shell/*`, leaving the browser shell concentrated in shell-owned code plus the Win32 host.

## 3. Current State

### 3.1 Configure-Time Coupling

The default repository configure path no longer hard-requires CEF.

Current behavior:

- `AW_BUILD_CEF_SHELL` defaults to `OFF`
- `AW_BUILD_HEADLESS_SHELL` defaults to `ON`
- configure succeeds without fetched CEF
- CEF discovery only runs when the optional CEF lane is explicitly enabled
- the official preset/script path is now Ninja-only rather than IDE-specific generators
- the official presets are:
  - `ninja-debug`
  - `ninja-release`
  - `ninja-debug-swift-shell`
  - `ninja-release-swift-shell`
  - `ninja-debug-cef`
  - `ninja-release-cef`
- the official script entry points are:
  - `scripts/configure.ps1`
  - `scripts/build.ps1`
  - `scripts/test.ps1`
  - `scripts/selfcheck.ps1`
  - `scripts/workflow.ps1`
- on Windows, `scripts/windows_msvc_bootstrap.ps1` provides minimal MSVC environment provisioning when `cmake` or `ninja` are not already on `PATH`
- PowerShell wrappers remain thin convenience entrypoints and delegate directly to preset-backed commands
- direct `cmake --preset ...` invocation assumes CMake, Ninja, and the host compiler environment are already available in the current shell

### 3.2 Compile-Time Coupling

The repository now has a real core/headless path:

- `integri_contracts`
- `integri_policy`
- `integri_runtime`
- `integri_util`
- `integri_storage`
- `integri_core_integrations`
- `integri_live_shell`
- `integri_headless_shell`
- `IntegritellentRunnerCore`

The optional CEF lane still carries a large shell-specific source aggregation and remains the next cleanup target.
It now links `integri_cef_shared` and more of the shared `integri_*` libraries instead of recompiling as much core/support code directly.
It no longer needs to carry headless shell sources or the old headless selfcheck entrypoint.

The shared-header situation is better than before:

- `LiveBrowserManager` is now expressed in shell-api terms
- CEF value conversion now lives in `shells/cef-shell/cef_json.*`
- browser-surface adaptation now lives in `shells/cef-shell/cef_browser_surface.*`

### 3.3 Link-Time Coupling

The optional CEF executables still link:

- `libcef_dll_wrapper`
- `libcef_lib`
- `${CEF_STANDARD_LIBS}`

The main link-time barrier is now limited to the optional CEF lane.
The default core/headless lane no longer links CEF.

### 3.4 Runtime Coupling

After build, only the optional CEF targets receive CEF binaries/resources.

CI is now split into two shapes:

- `.github/workflows/core-headless.yml`
  - default no-CEF lane
  - Windows / macOS / Linux matrix
  - Ninja-only
  - configures/builds `out/build-core`
  - runs `IntegritellentRunnerCore`
- `.github/workflows/e2e.yml`
  - conditional CEF shell lane
  - guarded by `vars.AW_ENABLE_CEF_E2E == 'true'`
  - configures/builds `out/build-cef`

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
- `shells/swift-shell/*` now exists as an Apple-native SwiftPM bootstrap on an opt-in Apple lane
- `shells/cef-shell/devtools_client.h` now owns the CEF-only DevTools protocol client instead of leaving that implementation under `src/bridge/*`
- `shells/cef-shell/win/main_window.h` now owns the Win32/CEF host responsibilities that used to sit under `src/app/win/*`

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

- `MainWindow` is still a large shell-specific host coordinator under `shells/cef-shell/win/*`
- file picker / external open / window host are declared but not yet broadly adopted
- task-runner usage is only partially migrated and still needs broader adoption outside the current offline-cache / snapshot capture seam

## 7. Headless Shell Rule

Headless shell now exists in source, has a dedicated library target, and is exercised by `IntegritellentRunnerCore`.

It should provide at least:

- a fake or in-memory window host
- a deterministic file picker stub
- a deterministic external-open stub
- a browser-surface placeholder that exercises orchestration without requiring a browser engine
- a minimal event loop or synchronous host model suitable for runner/selfchecks

## 8. Runner Split Rule

`shells/cef-shell/runner_main.cc` still mixes:

- contract/runtime/storage selfchecks
- CEF/browser lifecycle selfchecks
- browser harness code
- render-process/native bridge test harness code

The file no longer owns the `plugin`, `capability-registry`, `policy-decision`, `agent-audit`, `collab`, `world-state`, `world-events`, `share`, `snapshot`, `storage-gc`, or `env-isolation` selfcheck bodies.
That logic now lives under `tools/runner-common/*`, and the CEF runner only retains shell-on wrappers for those entrypoints.

The Windows single-instance check is now also shell-owned outside the runner body:

- `shells/cef-shell/win/single_instance_selfcheck.*`
- `shells/cef-shell/runner_platform_support.*`
- `shells/cef-shell/runner_cef_app.*`
- `shells/cef-shell/runner_browser_window.*`
- `shells/cef-shell/runner_selfcheck_support.*`
- `shells/cef-shell/runner_tracked_browser_support.*`

`runner_main.cc` now delegates that process/window check instead of embedding it inline.
The CEF runner app object is also shell-owned outside the runner body instead of being declared inline.
The hidden window lifecycle, tracked-browser/devtools helpers, and CEF selfcheck utility layer are now shell-owned support files as well, so `runner_main.cc` no longer embeds those Win32/CEF host primitives inline.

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
  - optional CEF lane still carries a large shell-specific source list even though it now links shared core/support libraries
- `CMakePresets.json`
  - now the official Ninja-only preset surface
  - must not reintroduce Visual Studio generator presets
- `.github/workflows/e2e.yml`
  - still carries the older large CEF integration lane
- `scripts/package.ps1`
  - intentionally remains a shell-on Windows packaging path and must continue opting into `out/build-cef`
  - now stages non-CEF runtime support DLLs from both the shell build output and the vcpkg runtime bin instead of assuming every dependency is emitted directly into `bin/<config>`
- `shells/cef-shell/ipc_router.h`
  - still the browser-side message-router shell coordinator
- `shells/cef-shell/client_handler.h`
  - still the shared browser-instance CEF client implementation
- `shells/cef-shell/client_app.h`
  - still the browser/renderer process shell entrypoint
- `shells/cef-shell/scheme_handler.h`
  - still the CEF resource/scheme shell implementation
- `shells/cef-shell/win/main_window.h`
  - still the Win32 host shell implementation
- `shells/cef-shell/devtools_client.h`
  - still a shell-owned DevTools implementation detail, but no longer in a shared bridge path
- `shells/cef-shell/runner_main.cc`
  - still the mixed core + CEF runner
- `.github/workflows/core-headless.yml`
  - now defines the default no-CEF lane, but still needs broader selfcheck coverage over time

## 11. Documentation Policy

This file is the technical source of truth for build-graph and shell decoupling.

Other docs should reference it instead of restating the same build-graph rules in parallel prose:

- `docs/remediation/spec-to-code-mapping.md`
- `docs/remediation/refactor-roadmap.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/headless-shell.md`
- `docs/CI.md`
