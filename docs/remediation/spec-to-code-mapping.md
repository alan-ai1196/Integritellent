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

The immediate priority is still build-graph decoupling.
The current repository now has a real no-CEF configure/build path and a default core/headless workflow, so the current extension work item is:

- cross-platform default no-shell development
- Ninja-only official configure/build entry points
- explicit shell opt-in lanes
- `swift-shell` placeholder placement
- continued optional CEF lane cleanup

## Build Graph Coupling Map

### Default No-CEF Path Now Landed

The repository now has a real default no-CEF lane:

- `./scripts/configure.ps1 -BuildDir out/build-core -Config Release`
- `./scripts/build.ps1 -BuildDir out/build-core -Config Release`
- `bash ./scripts/configure.sh --build-dir out/build-core --config Release`
- `bash ./scripts/build.sh --build-dir out/build-core --config Release`
- `cmake --preset ninja-release`
- `IntegritellentRunnerCore`

Recent portability wins on the same lane:

- `vcpkg.json` now depends on `libsodium` instead of `bcrypt`
- `src/util/hash.cc` and `src/store/store_api.cc` initialize `libsodium`
- `src/integrations/storage_governance.cc` now applies storage-GC deletion as permanent delete on every platform
- `src/app/ipc_response.*` now holds the response carrier used by pure query/command services, instead of forcing them through `src/app/cef/ipc_handler_support.*`
- `integri_app_support` now builds part of the CEF-free service layer that used to be compiled only through `integri_cef_shared`
- `IntegritellentRunnerCore` now also runs `--world-state-selfcheck`
- `IntegritellentRunnerCore` now also runs `--world-events-selfcheck`
- `src/app/world_state_service.*` now holds the shared world-state/world-action implementation instead of keeping that logic embedded in `src/app/cef/ipc_router.cc`
- `src/runner/world_state_selfcheck.*` now validates `src/app/world_state_service.*` and `src/app/agent_state_query.*` from the core runner instead of leaving `world-state` coverage exclusive to the CEF runner
- `src/app/agent_state_query.*` and `src/app/event_stream_query.*` now also live outside the `src/app/cef/*` directory tree
- `src/app/ui_settings_query.*`, `src/app/storage_governance_query.*`, and `src/app/storage_gc_command.*` now also live outside the `src/app/cef/*` directory tree
- `src/app/capability_handler_deps.h` now holds the shared dependency bundle that used to be declared inside `shells/cef-shell/ipc_capability_handler.h`
- `src/app/capability_registry_query.*`, `src/app/capability_registry_support.*`, `src/app/plugin_registry_query.*`, `src/app/plugin_registry_policy_projection.*`, and `src/app/policy_runtime_support.*` now also live outside the `src/app/cef/*` tree
- sync/plugin invoke helper headers now depend on `src/app/capability_handler_deps.h` directly instead of pulling the full `ipc_capability_handler.h` entrypoint
- `src/app/agent_action_command.*`, `src/app/agent_replay_command.*`, and `src/app/agent_audit_config_command.*` now also live outside the `src/app/cef/*` tree
- `src/app/sync_capability_queries.*` now also lives outside the `src/app/cef/*` tree
- `src/app/ipc_infrastructure_envelope.h` now also lives outside the `src/app/cef/*` tree
- `src/app/sync_capability_queries.*` now also lives outside the `src/app/cef/*` tree
- `src/app/collab_invoke_capabilities.*` and `src/app/settings_update_capabilities.*` now also live outside the `src/app/cef/*` tree
- `shells/cef-shell/ipc_handler_support.*` now holds the remaining CEF callback glue instead of keeping it under `src/app/cef/*`
- shell-owned capability callback/invoke helpers now also live under `shells/cef-shell/*`
- `shells/cef-shell/ipc_desktop_graph_handler.*` now owns the `world.state.query` / `world.action.apply` CEF callback shell
- `shells/cef-shell/ipc_env_handler.*`, `shells/cef-shell/ipc_infrastructure_handler.*`, and `shells/cef-shell/ipc_share_template_handler.*` now also own their CEF callback shells
- `shells/cef-shell/ipc_snapshot_handler.*`, `shells/cef-shell/ipc_workspace_handler.*`, and `shells/cef-shell/ipc_live_browser_handler.*` now also own their CEF callback shells
- `shells/cef-shell/ipc_settings_plugin_storage_handler.*` now also owns the settings/plugin-storage callback shell

The official shell-on lane is now explicit:

- `./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell`
- `./scripts/build.ps1 -BuildDir out/build-cef -Config Release`
- `cmake --preset ninja-release-cef`

Direct `cmake --preset ...` invocation assumes CMake, Ninja, and the host compiler environment are already available in the current shell.
On Windows, the wrapper scripts remain the supported way to provision that environment automatically.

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

Migrated selfchecks on that lane:

- `--headless-shell-selfcheck`
- `--plugin-selfcheck`
- `--capability-registry-selfcheck`
- `--policy-decision-selfcheck`
- `--storage-gc-selfcheck`
- `--env-isolation-selfcheck`
- `--world-state-selfcheck`
- `--world-events-selfcheck`

### Remaining Compile-Time Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF lane still owns a large shell-specific source aggregation | `CMakeLists.txt` | The default path is fixed, and the optional CEF lane now links shared libs via `integri_cef_shared`, but it still needs cleaner shell-only boundaries | Continue decomposing optional CEF targets around the new core libs |
| Pure query/command support still lives under `src/app/cef/*` path prefixes | `src/app/cef/plugin_registry_query.*`, selected capability dispatch helpers | state/event/settings/storage services have already moved out, but some pure query and dispatch code still advertises CEF ownership by path | Continue pulling pure services toward core-neutral ownership and eventually move file paths out of `src/app/cef/*` |
| `MainWindow` still lives in the old shell location | `src/app/win/main_window.h`, `src/app/win/main_window.cc` | The header is shell-specific and still sits outside the final shell target layout | Keep shrinking/moving Win32+CEF host ownership into shell-only target structure |
| `DevToolsClient` still exists as a CEF implementation header | `src/bridge/devtools_client.h` | It no longer leaks through shared seams, but it is still not in the final shell-owned location | Continue consolidating CEF implementation headers under shell-only ownership |

### Remaining Link-Time Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF executables still link `libcef_dll_wrapper`, `libcef_lib`, and `${CEF_STANDARD_LIBS}` | `CMakeLists.txt` | This is expected for the CEF lane, but it still needs to be isolated from CI default assumptions | Keep CEF linkage restricted to optional shell targets and shell-only jobs |

### Remaining Runtime Coupling

| Coupling point | Current files | Why it still matters | Required move |
| --- | --- | --- | --- |
| Optional CEF workflow still carries the old large shell lane | `.github/workflows/e2e.yml` | Core/headless is now the default lane, but the optional CEF job still needs cleanup | Continue reducing the CEF workflow to true shell integration checks |
| Shell-specific packaging and launch flows still need explicit shell ownership | `scripts/package.ps1`, `scripts/run.ps1`, release workflow/script surface | The default path is fixed, but shell-on flows must stay explicit and must not drift back into the default lane | Keep packaging/run scripts pinned to `out/build-cef` and explicit shell opt-in |
| Cross-platform delete semantics must stay shell-free | `src/integrations/storage_governance.cc`, `src/app/storage_gc_command.cc`, runner selfchecks | Storage governance is now part of the core/headless path, so delete semantics must not depend on recycle-bin shell APIs | Keep storage GC on permanent delete semantics and guard against `SHFileOperationW` / `FOF_ALLOWUNDO` reintroduction |

## Shell Reality Check

Current shell status:

- `shells/cef-shell/`
  - real adapter code exists
- `shells/headless-shell/`
  - real shell implementation exists
  - backed by `IntegritellentRunnerCore`
- `shells/swift-shell/`
  - formal placeholder for a future Apple-native shell
  - documentation only, no production target yet
- `shells/web-shell/`
  - placeholder
- `shells/unity-shell/`
  - placeholder

The main missing piece is no longer shell code.
It is workflow and target-graph cleanup.

## Active File-Level Conflicts

| Area | Current conflict files | Mandatory code move |
| --- | --- | --- |
| Optional CEF lane cleanup | `CMakeLists.txt`, `src/app/win/*`, `src/app/cef/*`, `src/bridge/devtools_client.*` | Continue reducing the CEF lane to shell-specific support over the new core libs |
| Optional CEF workflow cleanup | `.github/workflows/e2e.yml` | Keep core/headless as the default lane and reduce the CEF workflow to shell-only validation |
| Script/workflow target assumptions | scripts/workflows | Teach remaining scripts to distinguish core runner vs optional CEF targets |

## Immediate Next Code Moves

1. Keep shrinking optional CEF targets around the new core libraries.
2. Add more no-CEF selfchecks to `IntegritellentRunnerCore`, with `share` / `snapshot` now ahead of `world-state` and `world-events`.
3. Update remaining packaging or release flows to understand the new target graph.
