# PowerShell to Bash Migration Feasibility Audit

Date: 2026-04-06
Repository: Integritellent
Branch: refactor/second-desktop-v1

## 1. Executive Summary

This audit inspected all PowerShell scripts, shell scripts, CI workflows, CMake presets, CMake build graph ownership, and script callsites in docs.

Observed surface:
- 7 PowerShell scripts in scripts/
- 4 Bash scripts in scripts/
- 2 GitHub Actions workflows, with heavy pwsh usage in Windows jobs
- CMakePresets.json already provides Ninja-based configure/build workflow presets
- No CMake-native test/install/package surface yet (no enable_testing, add_test, install, or CPack usage)

Feasibility verdict:
- Full 1:1 replacement of all current PowerShell scripts with Bash is not safe today.
- A significant subset is directly replaceable now.
- The largest blockers are Windows toolchain bootstrapping and Windows-specific packaging/smoke orchestration.
- Several script responsibilities should move out of shell scripts and into CMake Presets, CMake/CTest/CPack, CI, or a small cross-platform helper.

Classification summary:
- A (directly replaceable): 2
- B (replaceable after refactor): 3
- C (should remain Windows-specific PowerShell helper): 1
- D (should be removed): 1

## 2. Script Inventory

| Script | Current purpose | Call entry points | Inputs | Outputs / side effects | Functional class | Covered by .sh or CMake | Suspected stale |
| --- | --- | --- | --- | --- | --- | --- | --- |
| scripts/configure.ps1 | Configure CMake with Ninja, vcpkg toolchain, shell toggles; auto-provision MSVC env on Windows | core-headless.yml (Windows), e2e.yml (Windows), package.ps1 fallback, docs/manual | BuildDir, Config, Triplet, BuildCefShell, FetchCef, SkipHeadlessShell | Creates build dir/cache; may delete non-Ninja cache dir; imports VsDevCmd env; runs cmake -S/-B | Build + environment init | Partial parity with scripts/configure.sh; CMakePresets overlaps but not used as single truth | No |
| scripts/build.ps1 | Build configured tree with cmake --build; enforces Ninja/build-type consistency; auto-provision MSVC env | core-headless.yml (Windows), e2e.yml (Windows), package.ps1 fallback, docs/manual | BuildDir, Config | Runs cmake --build; validates CMakeCache generator/type; imports VsDevCmd env | Build + environment init | Partial parity with scripts/build.sh; buildPresets exist but are not the primary path | No |
| scripts/check_boundaries.ps1 | Policy gate scanner (CEF leakage, path ownership, cross-platform delete semantics, build graph consistency) | core-headless.yml (Windows), e2e.yml, docs/manual | Mode switches + ReportPath | Scans repository with rg/Select-String; writes inventory; fails CI on violations | Boundary/policy/test gate | Fully covered by scripts/check_boundaries.sh | No |
| scripts/fetch_cef.ps1 | Download/extract/verify CEF binary package into third_party/cef (Windows64 default) | e2e.yml, README.md, docs/TROUBLESHOOTING.md | CefVersion, Dist, Platform, BaseUrl, ExpectedSha1, Force | Downloads tar.bz2, verifies SHA1, extracts/moves directory, validates expected files | Dependency fetch/bootstrap | No .sh equivalent; AW_FETCH_CEF option exists but is not wired in CMake | No |
| scripts/package.ps1 | Build UI and templates if needed; ensure shell-on native build; stage portable Windows package and run extensive smoke checks | e2e.yml, README.md, docs/RELEASE.md | Config, Version, BuildDir, OutDir | Invokes pnpm/python/configure/build; copies runtime artifacts; creates zip; runs APPDATA-isolated smoke validation | Packaging/release/smoke | No .sh equivalent; no CMake install/CPack replacement exists | No |
| legacy launcher script (removed in Phase 1) | Convenience launcher for Integritellent.exe from shell-on build output | No CI usage; only mentioned indirectly in remediation docs | BuildDir, Config, Url | Executes Integritellent.exe with root/url args | Run helper | No .sh equivalent; direct exe invocation already documented | Yes |
| scripts/run_core_selfchecks.ps1 | Run core selfcheck matrix for IntegritellentRunnerCore and collect output dirs | core-headless.yml (Windows), .vscode/tasks.json, docs/review references | RunnerBin, OutRoot | Creates output directories and executes fixed selfcheck list | Test gate/regression helper | Fully covered by scripts/run_core_selfchecks.sh | No |

Additional stale reference finding:
- docs/remediation/remediation-plan.md and docs/reviews/cef-react-architecture-audit.md still referenced a non-existent legacy API gate script before cleanup.

## 3. Migration Classification

Definitions:
- A: Direct Bash replacement without capability loss
- B: Replaceable, but only after refactor/move of responsibilities
- C: Should remain Windows-specific PowerShell helper
- D: Should be removed

Per-script classification:

1. scripts/check_boundaries.ps1 -> A
- A Bash equivalent already exists with feature parity.
- No Windows-only API dependency.
- CI already uses the Bash variant on Linux/macOS.

2. scripts/run_core_selfchecks.ps1 -> A
- Bash equivalent already exists with equivalent check matrix.
- No PowerShell-specific object-pipeline dependency.
- Can be switched to Bash entry on Windows once Windows Bash baseline is agreed.

3. scripts/configure.ps1 -> B
- Core logic is cmake argument forwarding and policy checks, which should move to presets.
- Current blocker is embedded Windows MSVC environment provisioning via vswhere + VsDevCmd import.
- Recommend extracting Windows bootstrap into a tiny dedicated helper and making Bash/presets the primary configure path.

4. scripts/build.ps1 -> B
- Core behavior is a thin cmake --build wrapper and cache validation.
- Same Windows environment bootstrap dependency as configure.ps1.
- Best migration is preset-driven build plus optional Windows bootstrap helper.

5. scripts/fetch_cef.ps1 -> B
- Script is mostly download/hash/extract glue and can be cross-platformized.
- Current implementation is Windows package specific (windows64 defaults and dll checks).
- Recommend moving metadata/selection logic to CI config + manifest file or Python helper, then exposing Bash wrapper.

6. scripts/package.ps1 -> C
- This script is deeply tied to Windows portable packaging and Windows runtime smoke semantics (APPDATA isolation, exe process handling, Windows runtime dll inventory).
- A Bash rewrite would be high-risk and mostly transliteration debt.
- Keep as Windows-specific helper in near term; migrate heavy file staging to CMake install/CPack or Python over time.

7. Legacy launcher script -> D
- Not used by active CI workflows.
- Functionality is trivial and duplicative with direct executable launch.
- Should be removed after doc cleanup, or replaced by a unified run helper if a real need emerges.

## 4. Non-Shell Logic That Should Move Elsewhere

The following responsibilities should not remain primarily in shell scripts:

1. Configure/build matrix defaults and policy
- Current smell: config/build dir/shell toggles repeated across ps1, sh, docs, workflows, and presets.
- Move to: CMakePresets.json as single source of truth.
- Required action: wrappers call cmake --preset and cmake --build --preset, not raw duplicated argument lists.

2. Selfcheck matrix ownership
- Current smell: run_core_selfchecks scripts hardcode check list and output structure.
- Move to: CMake/CTest (enable_testing + add_test + CTest presets).
- Benefit: test inventory lives in build graph, not duplicated in shell scripts and CI yaml.

3. Packaging file manifest and staging policy
- Current smell: package.ps1 owns giant hardcoded runtime file list and packaging structure.
- Move to: CMake install() + CPack, with optional Python validator/smoke helper.
- Benefit: package composition versioned in build graph, not in long shell script.

4. CEF fetch metadata and version/hash policy
- Current smell: fetch_cef.ps1 carries package metadata and checksum as script constants.
- Move to: CI variables + manifest file (json/yaml), optionally consumed by Python helper.
- Benefit: easier updates and less shell-specific drift.

5. Build-graph consistency static checks
- Current smell: check_boundaries scripts grep literal fragments from CMake and workflow yaml.
- Move to: dedicated CI validation script/tool (Python preferred), optionally invoked by CTest/CI.
- Benefit: less brittle string-fragment checks and clearer diagnostics.

6. AW_FETCH_CEF dead-path configuration
- Current smell: AW_FETCH_CEF option exists in CMake and wrappers but is not consumed by CMake build graph.
- Move to: either fully implement fetch behavior in build tooling or remove the option entirely.

## 5. Migration Decision Table

| PowerShell script | Role | Class | Recommended destination | Need new .sh | Should switch to preset commands | Risk |
| --- | --- | --- | --- | --- | --- | --- |
| scripts/configure.ps1 | Configure + Windows toolchain bootstrap | B | Split into Bash primary wrapper + tiny Windows env helper; preset-driven configure | No (already exists) | Yes | Medium |
| scripts/build.ps1 | Build + Windows toolchain bootstrap | B | Split into Bash primary wrapper + tiny Windows env helper; preset-driven build | No (already exists) | Yes | Medium |
| scripts/check_boundaries.ps1 | Boundary/policy gate | A | Consolidate on scripts/check_boundaries.sh (CI and docs) | No (already exists) | N/A | Low |
| scripts/fetch_cef.ps1 | CEF fetch/bootstrap | B | Add fetch_cef.sh or Python helper + optional Bash wrapper; CI metadata-driven | Yes | Indirectly (through CEF preset/lane) | Medium |
| scripts/package.ps1 | Windows portable packaging + smoke | C | Keep as Windows helper now; incrementally move staging to install()/CPack/Python | Optional (later) | Partially (build/config steps only) | High |
| Legacy launcher script | Launcher convenience | D | Remove after doc cleanup | No | N/A | Low |
| scripts/run_core_selfchecks.ps1 | Core runner selfchecks | A | Consolidate on scripts/run_core_selfchecks.sh; later migrate checks to CTest | No (already exists) | Yes (ctest --preset later) | Low |

## 6. Recommended Target Architecture

Target direction: CMake + Ninja core, Bash primary entry, minimal Windows-specific PowerShell helpers.

Keep Bash scripts as primary entry:
- scripts/configure.sh
- scripts/build.sh
- scripts/check_boundaries.sh
- scripts/run_core_selfchecks.sh
- add scripts/fetch_cef.sh (or Bash wrapper over Python helper)

Keep PowerShell only where Windows-native behavior is still required:
- packaging/release smoke helper (current scripts/package.ps1, eventually narrowed)
- optional tiny Windows environment bootstrap helper for MSVC/VsDevCmd initialization

Delete or retire:
- remove legacy launcher script
- remove stale doc references to the non-existent legacy API gate script

Unify into CMakePresets.json:
- default no-shell presets
- explicit shell-on presets
- triplet and cache variable defaults currently duplicated in wrappers/docs

Unify into CMake/CTest/CPack:
- selfcheck registration (CTest)
- install/staging manifest and packaging (install + CPack)
- eliminate shell-side duplication of package file manifest

Developer minimal workflows:

Windows minimal workflow:
1. ensure toolchain environment (either pre-opened Dev shell or tiny helper)
2. bash ./scripts/configure.sh --build-dir out/build-core --config Release
3. bash ./scripts/build.sh --build-dir out/build-core --config Release
4. bash ./scripts/run_core_selfchecks.sh --runner-bin ./out/build-core/bin/Release/IntegritellentRunnerCore.exe

macOS/Linux minimal workflow:
1. export VCPKG_ROOT (and VCPKG_OVERLAY_PORTS when needed)
2. bash ./scripts/configure.sh --build-dir out/build-core --config Release
3. bash ./scripts/build.sh --build-dir out/build-core --config Release
4. bash ./scripts/run_core_selfchecks.sh --runner-bin ./out/build-core/bin/Release/IntegritellentRunnerCore

CI unified entry expectation:
- core-headless workflow: call Bash wrappers on all OSes (including Windows) for configure/build/boundary/selfchecks
- e2e workflow: keep Windows shell lane explicit; call Bash for generic steps, keep PowerShell only for Windows-specific packaging/smoke until packaging refactor lands

## 7. Phased Migration Plan

Phase 1: Inventory cleanup and entry-point unification (no behavior change)
- Remove the legacy launcher script and clean stale references.
- Remove docs references to the non-existent legacy API gate script.
- Standardize docs on one primary entry pattern: Bash wrappers + preset equivalents.
- Keep existing PowerShell scripts functional for compatibility.

Phase 2: Thin-wrapper migration to Bash/presets
- Make configure/build wrappers preset-first (cmake --preset / cmake --build --preset).
- Extract Windows toolchain setup into a tiny helper; stop duplicating cmake argument matrices in ps1 and sh.
- Add Bash-capable CEF fetch entry (or Python helper) and shift CI fetch step away from PowerShell-only path.
- Move run_core_selfchecks matrix definition toward CTest presets.

Phase 3: Retain only necessary Windows-specific PowerShell helpers
- Keep only packaging/smoke PowerShell helper(s) that still rely on Windows-native behavior.
- Route all generic build/test/policy gates through Bash + CMake presets.
- Continue moving packaging manifest and validations into CMake/CPack/Python to shrink remaining PowerShell footprint.

## 8. Risks, Unknowns, and Blockers

Primary blockers to full replacement today:

1. Windows toolchain environment bootstrap
- configure.ps1/build.ps1 currently import VsDevCmd env automatically.
- Pure Bash on Windows is fragile unless compiler environment is already initialized.

2. Packaging complexity and regression risk
- package.ps1 does much more than zipping (runtime dependency staging + smoke checks + APPDATA isolation + unicode path checks).
- A direct Bash transliteration would be high-risk and hard to maintain.

3. Preset/script drift
- Defaults differ across surfaces (examples include out/build-core vs out/build vs out/ninja-*).
- Until preset-first workflow is enforced, shell drift will continue.

4. Dead/ambiguous configuration flags
- AW_FETCH_CEF is exposed but not wired to a real build action.
- This creates confusion in migration design and user expectations.

5. Historical doc residue
- Non-existent script references remain and can mislead migration work.

## 9. Final Verdict

Can all current PowerShell scripts be replaced by Bash right now?

No.

What is the practical verdict?
- Generic build/test/policy scripts can be Bash-first.
- Windows-native packaging/smoke should remain a PowerShell helper in the near term.
- Toolchain bootstrap should be reduced to a minimal Windows helper, while primary entry moves to Bash + presets.

Most recommended future structure:
- Bash as the primary project script interface.
- CMakePresets/CMake/CTest/CPack as the real source of truth.
- PowerShell kept only for necessary Windows-native auxiliary behavior.
