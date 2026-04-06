# CMake Audit

## Current Problems (Before This Change)

- Top-level `CMakeLists.txt` used an inflated minimum (`3.29`) without feature-level justification.
- Language standard and compiler options were mostly global/repeated:
  - global `CMAKE_CXX_STANDARD*`
  - global `add_compile_options(...)` for MSVC
  - repeated per-target compile options/definitions in multiple targets.
- CMake presets had no `workflowPresets`, so local orchestration and CI command graphs could drift.
- `CMakeUserPresets.json.example` inherited a retired Visual Studio preset name.
- macOS overlay ports were configured in vcpkg setup, but not explicitly preserved at configure-time in CI.

## Implemented Modernization Items

1. Target-based project defaults
- Introduced `integri_project_options` as an `INTERFACE` target.
- Moved standard/options/definitions to target graph:
  - `target_compile_features(... cxx_std_20)`
  - `target_compile_options(... /utf-8 /W4 /permissive- /external:...)` (MSVC-gated)
  - Windows compile definitions via generator expressions.
- Added helper `aw_apply_common_target_defaults(...)` and wired targets to it.
- Removed duplicated per-target compile definitions/options blocks where replaced by shared target defaults.

2. Runtime library handling modernized to target scope
- Replaced broad global runtime assignment with per-target runtime property application through helper defaults.
- Kept explicit runtime property assignment for `libcef_dll_wrapper` in the optional CEF path.

3. Presets modernization
- `CMakePresets.json` baseline updated to CMake `3.25.0`.
- Added `workflowPresets`:
  - `ninja-workflow-debug`
  - `ninja-workflow-release`
  - `ninja-workflow-debug-cef`
  - `ninja-workflow-release-cef`
- Updated `CMakeUserPresets.json.example` to inherit active Ninja presets.

4. Baseline enforcement in scripts/CI
- Added explicit CMake minimum checks to:
  - `scripts/configure.ps1`
  - `scripts/configure.sh`
- Added CI step in `core-headless` to validate CMake baseline.
- Updated macOS configure step to pass `VCPKG_OVERLAY_PORTS` explicitly.

## Final Minimum Version Derivation

Final minimum: **CMake 3.25.0**.

Derivation:
- `CMakePresets.json` uses schema `version: 6` and now actively uses `workflowPresets`.
- `workflowPresets` require CMake 3.25+.
- Core CMake language features used by this repository (target-based options, compile features, generator expressions, `CONFIGURE_DEPENDS` glob) do not force a higher baseline than 3.25.
- Therefore, baseline is set to `3.25` and top-level now uses:
  - `cmake_minimum_required(VERSION 3.25...3.31)`

Why not lower:
- Lower than 3.25 would break the adopted preset workflow graph (`workflowPresets`).

Why not higher:
- No adopted feature requires >3.25.
- Version inflation from 3.29 was removed because it was not backed by actual feature requirements.

## Not Implemented (And Why)

- `target_sources(FILE_SET HEADERS)` migration:
  - Not adopted now due high churn vs low immediate payoff in a non-install/export-heavy graph.
  - Would require broad source list restructuring without direct CI reliability gain.

- `target_link_options()` migration:
  - Not adopted because there were no significant hand-spliced linker flags to replace.

- `add_custom_target` -> `add_custom_command(OUTPUT ...)` for codegen:
  - No relevant project-local codegen custom targets found in top-level build graph.

- Ninja-specific `CODEGEN` / `INSTALL_PARALLEL` adoption:
  - Not adopted due limited practical gain for current CI and no install-stage bottleneck in default lane.

- Apple `.xcframework` compatibility migration:
  - Not adopted because current dependency and shell strategy does not consume `.xcframework` artifacts in the active build paths.
