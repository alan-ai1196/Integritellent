# Spec To Code Mapping

This file maps the active architecture and contract documents to the current codebase, with special focus on build-graph decoupling and shell-boundary enforcement.

## Source Of Truth Inputs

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
- `docs/architecture/headless-shell.md`
- `docs/architecture/path-ownership.md`

If this file conflicts with older remediation notes or historical reviews, the files above win.

## Current Priority Override

The immediate priority is still build-graph decoupling.
The current repository now has a real no-CEF configure/build path and a default core/headless workflow, so the current extension work item is:

- cross-platform default no-shell development
- Ninja-only official configure/build entry points
- explicit shell opt-in lanes
- `swift-shell` bootstrap placement and Apple-only opt-in lane wiring
- graph-asset / structured-data-authority clarification as supporting contract work
- continued optional CEF lane cleanup

That supporting contract work must not reset or derail the active swift-shell/bootstrap line.

## Build Graph Coupling Map

### Default No-CEF Path Now Landed

The repository now has a real default no-CEF lane:

- `cmake --workflow --preset ninja-workflow-release`
- `ctest --preset ninja-selfcheck-release`
- `cmake --preset ninja-release`
- `IntegritellentRunnerCore`

Recent portability wins on the same lane:

- `vcpkg.json` now depends on `libsodium` instead of `bcrypt`
- `engine/util/hash.cc` and `engine/store/store_api.cc` initialize `libsodium`
- `engine/integrations/storage_governance.cc` now applies storage-GC deletion as permanent delete on every platform
- `engine/util/build_info.cc` now reads the optional shell CEF version from generated build metadata instead of including `cef_version.h`
- `engine/util/*` now owns the shell-free utility layer that no longer belongs in `src/util/*`
- `engine/audit/action_log.*` now owns the append-only audit log implementation that no longer belongs in `src/audit/*`
- `engine/store/*` now owns the shell-free storage layer that no longer belongs in `src/store/*`
- `engine/util/archive_zip.*` now replaces direct CEF zip helpers for `engine/integrations/template_share.cc` and `engine/integrations/support_bundle.cc`
- `engine/util/archive_zip.*` now also replaces the old `CefZipReader` inspection path used by the shell-on `share-selfcheck`
- `tools/runner-common/runner_support.*` now owns the shared runner helper layer for run roots, APPDATA injection, portable timestamps, and SQLite handles instead of leaving those helpers buried in `shells/cef-shell/runner_main.cc`
- `tools/runner-common/selfcheck_projection_support.*` now owns the shared pane/property projection helpers used by `share`, `snapshot`, and related runner selfchecks instead of leaving them buried in the CEF runner
- `tools/runner-common/share_selfcheck_support.*` now owns the shared URL/manifest/ZIP/SQLite validation helpers used by `share-selfcheck` instead of leaving them buried in the CEF runner
- `tools/runner-common/share_selfcheck.*` now owns the shell-free `share-selfcheck` body and `IntegritellentRunnerCore` now runs `--share-selfcheck`
- `tools/runner-common/snapshot_selfcheck_support.*` now owns the shared payload/log/validation helpers used by `snapshot-selfcheck` instead of leaving them buried in the CEF runner
- `tools/runner-common/snapshot_selfcheck.*` now owns the shell-free `snapshot-selfcheck` body and `IntegritellentRunnerCore` now runs `--snapshot-selfcheck`
- `tools/runner-common/storage_gc_selfcheck.*` now owns the shared `storage-gc-selfcheck` body and both runner entrypoints forward into it
- `tools/runner-common/env_isolation_selfcheck.*` now owns the shared `env-isolation-selfcheck` body and both runner entrypoints forward into it
- `tools/runner-common/registry_policy_selfchecks.*` now owns the shared `plugin`, `capability-registry`, and `policy-decision` selfcheck bodies and both runner entrypoints forward into them
- `tools/runner-common/agent_audit_selfcheck.*` now owns the shared `agent-audit-selfcheck` body and both runner entrypoints forward into it
- `tools/runner-common/collab_selfcheck.*` now owns the shared `collab-selfcheck` body and both runner entrypoints forward into it
- `shells/cef-shell/runner_main.cc` now only forwards `plugin`, `capability-registry`, `policy-decision`, `agent-audit`, `collab`, `world-state`, `world-events`, `share`, `snapshot`, `storage-gc`, and `env-isolation` selfchecks into shared runner-common implementations instead of owning those bodies
- `shells/cef-shell/win/single_instance_selfcheck.*` now owns the Windows single-instance selfcheck body instead of leaving it inline in `runner_main.cc`
- `shells/cef-shell/runner_platform_support.*` now owns the shell-only logging, process command-line quoting, executable resolution, log polling, and window-count helpers used by the single-instance shell check
- `shells/cef-shell/runner_cef_app.*` now owns the shell-specific `RunnerCefApp` type instead of leaving the CEF app object inline in `runner_main.cc`
- `shells/cef-shell/runner_browser_window.*` now owns the hidden-window lifecycle, delayed UI task helper, and runner browser harness instead of leaving those shell primitives inline in `runner_main.cc`
- `shells/cef-shell/runner_selfcheck_support.*` now owns the reusable CEF-runner selfcheck utility layer for isolated run roots, APPDATA overrides, CEF settings bootstrap, file URL conversion, and shell-owned file copy/read/write helpers instead of leaving that support inline in `runner_main.cc`
- `shells/cef-shell/runner_tracked_browser_support.*` now owns the tracked-browser lifecycle, offline preview client, DevTools wait helper, and atomic temp-file writes instead of leaving that browser/devtools support inline in `runner_main.cc`
- `shells/cef-shell/runner_native_bridge_runtime_selfcheck.*` now owns the browser/bootstrap/runtime-dispatch body used by the native-lifecycle selfcheck instead of leaving that browser orchestration inline in `runner_main.cc`
- `shells/cef-shell/native_lifecycle_selfcheck.*` now owns the native-lifecycle shell check body and repo-root source validation instead of leaving that shell-specific verification inline in `runner_main.cc`
- `shells/cef-shell/livepane_selfcheck.*` now owns the live-pane browser harness, client callbacks, and shell-only selfcheck body instead of leaving that browser orchestration inline in `runner_main.cc`
- `shells/cef-shell/quick_resume_selfcheck.*` now owns the quick-resume browser capture, offline preview, and artifact persistence body instead of leaving that browser orchestration inline in `runner_main.cc`
- `engine/shell_api/task_runner.h` now owns the shell-neutral post/delay scheduling contract used by shell orchestration
- `engine/runtime/log_event_sink.h` now owns the shell-neutral log-event observer contract consumed by `log_indexer`
- `engine/integrations/log_indexer.*`, `engine/integrations/log_indexer_service.*`, `engine/integrations/template_share.*`, and `engine/integrations/support_bundle.*` now own the shell-free integration logic that used to live under `src/integrations/*`
- `engine/app/*` now owns most of the shell-free query/command/service support layer that used to live under `src/app/*`
- `engine/bridge/*` now owns the shell-neutral action/snapshot/risk/interactable support layer that no longer belongs in `src/bridge/*`
- `engine/app/ipc_response.*` now holds the response carrier used by pure query/command services, instead of forcing them through `shells/cef-shell/ipc_handler_support.*`
- `integri_app_support` now builds part of the CEF-free service layer that used to be compiled only through `integri_cef_shared`
- `IntegritellentRunnerCore` now also runs `--world-state-selfcheck`
- `IntegritellentRunnerCore` now also runs `--world-events-selfcheck`
- `engine/app/world_state_service.*` now holds the shared world-state/world-action implementation instead of keeping that logic embedded in the older CEF router path
- `tools/runner-common/world_state_selfcheck.*` now validates `engine/app/world_state_service.*` and `engine/app/agent_state_query.*` from the core runner instead of leaving `world-state` coverage exclusive to the CEF runner
- `engine/app/agent_state_query.*` and `engine/app/event_stream_query.*` now also live outside `src/app/*`
- `engine/app/ui_settings_query.*`, `engine/app/storage_governance_query.*`, and `engine/app/storage_gc_command.*` now also live outside `src/app/*`
- `engine/app/capability_handler_deps.h` now holds the shared dependency bundle that used to be declared inside `shells/cef-shell/ipc_capability_handler.h`
- `engine/app/capability_registry_query.*`, `engine/app/capability_registry_support.*`, `engine/app/plugin_registry_query.*`, `engine/app/plugin_registry_policy_projection.*`, and `engine/app/policy_runtime_support.*` now also live outside `src/app/*`
- sync/plugin invoke helper headers now depend on `engine/app/capability_handler_deps.h` directly instead of pulling the full `ipc_capability_handler.h` entrypoint
- `engine/app/agent_action_command.*`, `engine/app/agent_replay_command.*`, and `engine/app/agent_audit_config_command.*` now also live outside `src/app/*`
- `engine/app/sync_capability_queries.*` now also lives outside `src/app/*`
- `engine/app/ipc_infrastructure_envelope.h` now also lives outside `src/app/*`
- `engine/app/collab_invoke_capabilities.*` and `engine/app/settings_update_capabilities.*` now also live outside `src/app/*`
- `shells/cef-shell/ipc_handler_support.*` now holds the remaining CEF callback glue instead of keeping it under `src/app/cef/*`
- shell-owned capability callback/invoke helpers now also live under `shells/cef-shell/*`
- `shells/cef-shell/ipc_desktop_graph_handler.*` now owns the `world.state.query` / `world.action.apply` CEF callback shell
- `shells/cef-shell/ipc_env_handler.*`, `shells/cef-shell/ipc_infrastructure_handler.*`, and `shells/cef-shell/ipc_share_template_handler.*` now also own their CEF callback shells
- `shells/cef-shell/ipc_snapshot_handler.*`, `shells/cef-shell/ipc_workspace_handler.*`, and `shells/cef-shell/ipc_live_browser_handler.*` now also own their CEF callback shells
- settings/plugin-storage callbacks are served by `shells/cef-shell/ipc_capability_handler.*` over `engine/app/settings_update_capabilities.*` (the former `ipc_settings_plugin_storage_handler.*` shell copy was dead and has been deleted)
- `shells/cef-shell/client_app.*`, `shells/cef-shell/client_handler.*`, `shells/cef-shell/ipc_router.*`, `shells/cef-shell/scheme_handler.*`, `shells/cef-shell/message_names.h`, and `shells/cef-shell/native_bridge_injection.h` now also own the remaining browser shell skeleton that used to live under `src/app/cef/*`
- `shells/cef-shell/devtools_client.*` now also owns the DevTools protocol implementation
- `shells/cef-shell/offline_cache_manager.*` now owns offline browser capture orchestration instead of leaving it under `src/app/*`
- `shells/cef-shell/snapshotter.*` now owns shell-triggered auto-snapshot capture instead of leaving it under `src/integrations/*`
- `shells/cef-shell/win/main_window.*` now also owns the Win32+CEF host shell
- `shells/cef-shell/app_main.cc` and `shells/cef-shell/runner_main.cc` now also own the shell-on CEF entrypoints

The official shell-on lane is now explicit:

- `./scripts/fetch_cef.ps1`
- `cmake --workflow --preset ninja-workflow-release-cef`
- `cpack --preset ninja-package-release-cef`
- `cmake --preset ninja-release-cef`

Direct `cmake --preset ...` invocation assumes CMake, Ninja, and the host compiler environment are already available in the current shell.
On Windows, `scripts/windows_msvc_bootstrap.ps1` is the minimal helper for provisioning MSVC env when needed.

The optional CEF lane now also links more shared support instead of recompiling all of it:

- `integri_contracts`
- `integri_policy`
- `integri_runtime`
- `integri_util`
- `integri_storage`
- `integri_core_integrations`
- `integri_live_shell`
- `integri_app_support`
- `integri_bridge_core`
- `integri_cef_adapters`
- `integri_cef_shared`

### Current `src/` Boundary Violation Scan

The current repository still keeps too much business and runtime ownership under `src/*`.
That is now the main blocker to finishing the engine/shell split.

Red shell-boundary violations discovered in the current tree:

- none at the moment

The current `src/*` tree no longer contains direct CEF includes, `windows.h`, or `shells/*` includes under the business/runtime ownership roots that are supposed to stay shell-free.
The remaining problem is ownership, not compile-time shell leakage.

Yellow ownership problems discovered in the current tree:

- none at the moment

Green transition area that still needs relocation but is no longer a shell-boundary violation:

- none at the moment

Migrated selfchecks on that lane:

- `--headless-shell-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--storage-gc-selfcheck`
- `--env-isolation-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`
- `--share-selfcheck`
- `--snapshot-selfcheck`

### Remaining Compile-Time Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF lane still owns a large shell-specific source aggregation | `CMakeLists.txt` | The default path is fixed, and the optional CEF lane now links shared libs via `integri_cef_shared`, but it still needs cleaner shell-only boundaries | Continue decomposing optional CEF targets around the new core libs |
| Remaining browser shell skeleton still spans shell entrypoints and host orchestration | `shells/cef-shell/*` | Callback handler ownership, DevTools protocol plumbing, and the Win32 host are now all in shell-owned paths, but browser orchestration is still concentrated there | Keep shrinking the browser shell around explicit shell-only orchestration seams |

### Remaining Link-Time Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF executables still link `libcef_dll_wrapper`, `libcef_lib`, and `${CEF_STANDARD_LIBS}` | `CMakeLists.txt` | This is expected for the CEF lane, but it still needs to be isolated from CI default assumptions | Keep CEF linkage restricted to optional shell targets and shell-only jobs |

### Remaining Runtime Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF workflow still carries the old large shell lane | `.github/workflows/e2e.yml` | Core/headless is now the default lane, but the optional CEF job still needs cleanup | Continue reducing the CEF workflow to true shell integration checks |
| Shell-specific packaging flows still need explicit shell ownership | `scripts/package.ps1`, release workflow/script surface | The default path is fixed, but shell-on flows must stay explicit and must not drift back into the default lane | Keep packaging pinned to `out/build-cef` and explicit shell opt-in |
| Cross-platform delete semantics must stay shell-free | `engine/integrations/storage_governance.cc`, `engine/app/storage_gc_command.cc`, runner selfchecks | Storage governance is now part of the core/headless path, so delete semantics must not depend on recycle-bin shell APIs | Keep storage GC on permanent delete semantics and guard against `SHFileOperationW` / `FOF_ALLOWUNDO` reintroduction |

## Shell Reality Check

Current shell status:

- `shells/cef-shell/`
  - real adapter code exists
- `shells/headless-shell/`
  - real shell implementation exists
  - backed by `IntegritellentRunnerCore`
- `shells/swift-shell/`
  - real SwiftPM bootstrap exists
  - Apple-only opt-in build lane exists
  - still non-default
  - now backed by a bridge-host subprocess for shared queries and supported node actions
  - still incomplete for broader mutation transport

## Asset Contract Mapping

- `docs/architecture/graph-asset-lifecycle.md`
  - semantic distinction between `Workspace`, `GraphAsset`, `Template`, `Run`, `Snapshot`, `Share`, and `Artifact`
- `docs/contracts/structured-data-authority.md`
  - machine-canonical vs structured-exchange vs narrative-layer rule
- `docs/contracts/asset-manifest.md`
  - field-level source of truth for asset metadata
- `docs/contracts/template-release-manifest.md`
  - field-level source of truth for current template release projection manifests
- `docs/contracts/template-registry-entry.md`
  - field-level source of truth for shell/browser-facing template listing entries
- `engine/contracts/asset_manifest.h/.cc`
  - minimal shared contract scaffold for future runtime/storage/shell integration
- `engine/contracts/template_release_manifest.h/.cc`
  - shared parse/validate/to-json contract for current template release projection manifests
- `engine/contracts/template_registry_entry.h/.cc`
  - shared parse/validate/to-json contract for template listing entries consumed by shells
- `engine/integrations/template_share.cc`
  - current export/import path now consumes the shared template release manifest contract rather than duplicating its shape indefinitely
- `shells/web-shell/`
  - placeholder
- `shells/unity-shell/`
  - placeholder

The main missing piece is no longer shell code.
It is workflow and target-graph cleanup.

## Active File-Level Conflicts

| Area | Current conflict files | Mandatory code move |
| --- | --- | --- |
| Optional CEF lane cleanup | `CMakeLists.txt`, `shells/cef-shell/*` | Continue reducing the CEF lane to shell-specific support over the new core libs |
| Optional CEF workflow cleanup | `.github/workflows/e2e.yml` | Keep core/headless as the default lane and reduce the CEF workflow to shell-only validation |
| Script/workflow target assumptions | scripts/workflows | Teach remaining scripts to distinguish core runner vs optional CEF targets |

## Immediate Next Code Moves

1. Keep shrinking the remaining browser shell around `shells/cef-shell/*` and the shell-on workflows/scripts that still assume Windows-specific packaging.
2. Keep `src/*` mechanically retired through path-ownership and build-graph gates so new runtime code cannot drift back there.
3. Continue converting core runner/tooling ownership to `tools/*` instead of letting new entrypoints drift back into `src/*`.
