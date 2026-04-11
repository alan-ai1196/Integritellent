Current Phase: AUTO-DECOUPLE-X / Cross-Platform Shell-Off Hardening
Current Step: `native_lifecycle_selfcheck.*` now owns the native-lifecycle shell check body and repo-root source validation; `runner_main.cc` no longer embeds that shell-specific verification inline. The next step is shrinking the remaining CEF runner root toward true browser/shell entry glue only.

Last Commit: [AUTO-DECOUPLE.X80] extract runner native bridge runtime selfcheck
Git HEAD summary:
- default no-CEF core/headless lane still passes
- optional CEF lane builds via `out/build-cef`
- `libsodium` already replaced `bcrypt` in core hashing/store paths
- current working step keeps cross-platform permanent delete semantics in storage governance
- current working step keeps `engine/util/archive_zip.*` as the cross-platform ZIP/archive seam replacing direct CEF ZIP helpers
- current working step keeps `world-state` and `world-events` selfchecks on `IntegritellentRunnerCore`
- current working step moves shell-owned browser capture/autosnapshot orchestration out of `src/*`
- current working step adds `engine/shell_api/task_runner.h`
- current working step adds `engine/runtime/log_event_sink.h`
- current working step adds `shells/cef-shell/cef_task_runner.*`
- current working step adds `shells/headless-shell/headless_task_runner.*`
- current working step moves `offline_cache_manager.*` under `shells/cef-shell/*`
- current working step moves `snapshotter.*` under `shells/cef-shell/*`
- current working step updates `log_indexer` / `log_indexer_service` to consume `ILogEventSink`
- current working step updates path-ownership and manifest-read gates to match current shell paths
- current working step moves `tools/runner-core/core_main.cc`
- current working step moves `tools/runner-common/world_state_selfcheck.*`
- current working step moves `tools/runner-common/world_events_selfcheck.*`
- current working step moves `engine/integrations/log_indexer.*`
- current working step moves `engine/integrations/log_indexer_service.*`
- current working step moves `engine/integrations/template_share.*`
- current working step moves `engine/integrations/support_bundle.*`
- current working step fixes `engine/util/archive_zip.cc` path-name conversion so ZIP creation no longer fails with `string too long`
- current working step moves most shell-free `src/app/*` support/query/service code into `engine/app/*`
- current working step moves `engine/util/*`
- current working step moves `engine/audit/action_log.*`
- current working step moves `engine/store/*`
- current working step removes `src/*` from active CMake source globs and include-directory defaults
- current working step upgrades path-ownership enforcement so any new active file under `src/*` fails CI unless explicitly allowlisted
- current working step teaches `scripts/package.ps1` to stage shell-on runtime support DLLs from both `bin/<config>` and `vcpkg_installed/.../bin`
- current working step routes shell-on `share-selfcheck` ZIP inspection through `engine/util/archive_zip.*`
- current working step moves shared run-root/APPDATA/SQLite helper code into `tools/runner-common/runner_support.*`
- current working step removes the old special-case `build_info` ownership from the CEF lane and returns it to `integri_util`

Current build graph status:
- default no-shell path:
  - `IntegritellentRunnerCore`
  - `integri_*` core libs
  - `integri_headless_shell`
  - `out/build-core`
- optional CEF path:
  - `Integritellent`
  - `IntegritellentRunner`
  - `integri_cef_shared`
  - `integri_cef_adapters`
  - `out/build-cef`
- shell placeholders:
  - `shells/headless-shell/*` real implementation
  - `shells/swift-shell/*` documented placeholder

Current CEF coupling status:
- default path remains CEF-free at configure/build/link/run time
- CEF is now an explicit shell lane dependency rather than the official build default
- optional CEF lane still contains shell-specific source aggregation that should keep shrinking
- remaining `src/*` work is now build-graph and gate retirement rather than active code migration

Current decoupling plan:
1. AUTO-DECOUPLE-0..6: establish shell-api, headless shell, no-CEF core runner, and default core/headless CI.
2. AUTO-DECOUPLE-X1: formalize cross-platform no-shell default semantics.
3. AUTO-DECOUPLE-X2: make Ninja the only official generator path.
4. AUTO-DECOUPLE-X3: align scripts with the same cross-platform shell-off default.
5. AUTO-DECOUPLE-X4: keep CI default on Windows/macOS/Linux core-headless.
6. AUTO-DECOUPLE-X5: add `swift-shell` placeholder structure and docs.
7. AUTO-DECOUPLE-X6: clean docs and source-of-truth references to match the new default path.
8. Continue removing Windows-only core semantics that block truly portable headless/core development.
9. Use target-based ownership so core targets consume engine-owned sources, shell targets consume shell-owned sources, and optional shell components stay opt-in.
10. Replace CEF zip helpers with a cross-platform archive library rather than hiding shell dependencies behind more `src/*` glue.
11. Keep CI split into default core/headless matrix and optional shell lanes with explicit concurrency/artifact handling.
12. Move remaining shell-owned orchestration from `src/*` into `shells/*` while introducing only shell-neutral seams (`ITaskRunner`, `ILogEventSink`) into `engine/*`.

Context7 decisions:
- CMake:
  - use target usage requirements with `PRIVATE` / `PUBLIC` / `INTERFACE` instead of path-based global assumptions
  - keep optional shell components as explicit targets instead of leaking shell compile requirements into shared targets
- GitHub Actions:
  - keep workflow/job `concurrency` groups explicit
  - keep matrix default on cross-platform core/headless
  - upload failure artifacts from the lane that owns the failing surface
- Archive/zip:
  - `libarchive` is the selected replacement direction for CEF zip helpers because it provides cross-platform archive read/write APIs (`archive_read_*`, `archive_write_*`) without shell coupling
- Filesystem/path handling:
  - prefer `std::filesystem` with `weakly_canonical`, `absolute`, and `error_code`-based flows for portable path resolution instead of platform-specific path APIs
- Task scheduling:
  - use an executor-style `Post` / `PostDelayed` shell seam rather than binding engine/runtime-adjacent code directly to `CefPostTask`
  - headless shell should provide a real queued/delayed implementation rather than an empty stub

Completed:
- default no-CEF configure/build path
- `IntegritellentRunnerCore`
- no-CEF selfchecks:
  - headless shell
  - plugin
  - capability registry
  - policy decision
  - storage GC
  - env isolation
  - world state
  - world events
- `engine/shell_api/*`
- `shells/headless-shell/*`
- `shells/cef-shell/*` adapters
- `core-headless.yml`
- conditional CEF workflow gate
- engine CEF leak gate
- build graph consistency gate
- optional CEF app/runner now link shared CEF support and shared core libs
- explicit `out/build-cef` build passes
- cross-platform crypto dependency moved from `bcrypt` to `libsodium`
- cross-platform archive dependency moved off CEF ZIP helpers to `libarchive`
- shell-neutral task scheduling seam:
  - `engine/shell_api/task_runner.h`
  - `shells/cef-shell/cef_task_runner.*`
  - `shells/headless-shell/headless_task_runner.*`
- shell-neutral log event sink seam:
  - `engine/runtime/log_event_sink.h`
- `src/*` red shell-boundary scan is now clean for:
  - direct CEF includes
  - `windows.h`
  - `#include "shells/..."`

In Progress:
- continue optional CEF lane cleanup around shell-only sources
- extract the remaining shell-only browser selfcheck support from `shells/cef-shell/runner_main.cc`
- peel the `native-bridge`, `livepane`, and `quick-resume` selfcheck bodies out of `runner_main.cc` now that tracked-browser and utility support are separate
- keep shrinking `native-lifecycle` so it only owns top-level assertions and shared-shell wiring
- move the `livepane` client/orchestrator/body into its own shell-owned file set
- move the `quick-resume` browser orchestration/body into its own shell-owned file set
- evaluate the remaining `runner_main.cc` ownership after `native-lifecycle` + `livepane` + `quick-resume` extraction and peel any thin shell wrappers still worth isolating
- migrate more pure-logic selfchecks into the core runner
- keep pushing CEF-free services toward core-neutral targets and paths
- keep shell-on packaging aligned with the decoupled build graph instead of assuming every runtime dependency sits in one output directory
- red `src/*` shell-boundary violations currently identified:
  - none
- yellow ownership residues currently identified:
  - none
- green transition area:
  - none

Next:
- continue optional CEF lane cleanup around shell-only sources
  - current highest-value shell-owned residue is the still-large browser shell surface under `shells/cef-shell/runner_main.cc` and `shells/cef-shell/win/main_window.cc`
  - immediate follow-up after the quick-resume extraction is auditing the remaining `runner_main.cc` surface for any last browser-only support worth isolating
- keep shell-on packaging explicit
  - package from `out/build-cef`
  - stage non-CEF runtime DLLs from both the shell build output and the vcpkg runtime bin
- migrate more pure-logic selfchecks to `IntegritellentRunnerCore`
  - next most valuable candidates: `share` and `snapshot`
- keep shell-free runner/tooling ownership under `tools/*`
  - `tools/runner-core/*`
  - `tools/runner-common/*`
- keep `src/*` mechanically retired
  - no active files under `src/*`
  - no active CMake include/source ownership through `${AW_ROOT_DIR}/src`
- keep core semantics on cross-platform libraries and shell-free filesystem behavior
- keep `src/*` retired and prevent new active ownership from drifting back into any old `src/*` runtime path
- keep CI enforcing:
  - `engine/*` must not include CEF, `windows.h`, or `shells/*`
  - retired `src/*` must not regain active business/runtime ownership except an explicit short-lived allowlist
  - handler manifest-read checks must follow `shells/cef-shell/*`, not the retired `src/app/cef/*` path

Build commands:
- `./scripts/configure.ps1 -BuildDir out/build-core -Config Release`
- `./scripts/build.ps1 -BuildDir out/build-core -Config Release`
- `bash ./scripts/configure.sh --build-dir out/build-core --config Release`
- `bash ./scripts/build.sh --build-dir out/build-core --config Release`
- `./scripts/configure.ps1 -BuildDir out/build-cef -Config Release -BuildCefShell`
- `./scripts/build.ps1 -BuildDir out/build-cef -Config Release`
- `cmake --preset ninja-release`
- `cmake --preset ninja-release-cef`

Selfcheck commands:
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --headless-shell-selfcheck --out-dir=out/core-selfchecks/headless`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --plugin-selfcheck --out-dir=out/core-selfchecks/plugin`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --capability-registry-selfcheck --out-dir=out/core-selfchecks/capability`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --policy-decision-selfcheck --out-dir=out/core-selfchecks/policy`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --storage-gc-selfcheck --out-dir=out/core-selfchecks/storage_gc`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --env-isolation-selfcheck --out-dir=out/core-selfchecks/env_isolation`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --world-state-selfcheck --out-dir=out/core-selfchecks/world_state`
- `./out/build-core/bin/Release/IntegritellentRunnerCore.exe --world-events-selfcheck --out-dir=out/core-selfchecks/world_events`

CI changes:
- `.github/workflows/core-headless.yml` is the default Windows/macOS/Linux matrix
- `.github/workflows/e2e.yml` is the explicit shell-on CEF lane
- build graph consistency gate now checks Ninja-only presets and shell-on workflow opt-in fragments
- cross-platform delete semantic gate now runs in the default and shell lanes

Risks:
- optional CEF lane still not fully library-factored
- core runner still does not cover share / snapshot subsets
- shell-on packaging remains Windows-specific by design until a non-CEF distribution story exists
- runner/package/build artifacts from old build dirs can still contain pre-Ninja caches until scripts reset them

Rollback notes:
- keep `state.md` local-only
- do not reintroduce default CEF requirement in configure/build/workflow
- do not restore Visual Studio generator as an official preset path






