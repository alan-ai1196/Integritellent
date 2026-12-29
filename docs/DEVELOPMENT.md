# Development and diagnostics

## Choose the smallest useful check

Use an isolated data directory for experiments. Keep the old working profile intact. Never open the only copy of a user's database for testing.

| Change | Local check |
| --- | --- |
| Workspace and build boundaries | Build `integri_workspace` alone, then the headless runner and boundary tests. |
| Storage, services, plug-ins, policy | Full CMake workflow and the relevant CTest selfchecks. |
| Mac transport, app or controls | Build the matching host and run the Swift suite. Check the real window on a clean profile. |
| Windows browser or packaging | Run the Windows CEF workflow, UI tests, packaging and portable smoke check on Windows. |

## Native build

Use CMake 3.25 or newer, Ninja, PowerShell 7, a C++20 compiler and a vcpkg checkout. Set `VCPKG_ROOT` to that checkout. On Windows load the MSVC environment. The shared presets and build targets live in [CMakePresets.json](../CMakePresets.json) and [CMakeLists.txt](../CMakeLists.txt).

```sh
cmake --workflow --preset ninja-workflow-release
cmake --build out/build-core --target integri_workspace
ctest --test-dir out/build-core --output-on-failure -R 'boundary|selfcheck.world_state|unit.store'
```

Use `out/build-core/ctest-selfchecks` for individual reports. The [headless workflow](../.github/workflows/core-headless.yml) covers Windows, Linux and macOS. The [optional browser workflow](../.github/workflows/e2e.yml) has a separate Windows dependency set. Check which jobs actually ran. A skipped shell job supplies no test evidence.

## Mac client

The current [Mac client](../shells/swift-shell/Package.swift) is a Swift package. The [host](../tools/swift-shell/bridge_host_main.cc) is a separate CMake target. For any Xcode interaction use [Xcode MCP](TECHNOLOGY.md#use-xcode-through-mcp). Verify the workspace belongs to this checkout, choose the SwiftShellApp scheme and the local Mac, then build and test through MCP. When the package is unavailable to the server, report the missing workspace explicitly. Do not claim a Swift package test run as an Xcode MCP test run.

Build the native host with the CMake Ninja preset. Keep all probe data outside the live profile.

```sh
cmake --preset ninja-release-swift-shell
cmake --build out/build-swift-shell --target IntegritellentSwiftShellBridgeHost
```

For host-backed checks, set these values in the launch environment.

| Variable | Value |
| --- | --- |
| `INTEGRITELLENT_SWIFT_SHELL_BRIDGE_HOST` | Absolute path to `out/build-swift-shell/bin/Release/IntegritellentSwiftShellBridgeHost` |
| `INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR` | Absolute path to the repository's `templates` directory |
| `INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR` | A new temporary directory for this run |
| `INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB` | Leave unset or point to an isolated copy. This overrides the application data location. |

The current host advertises its operation subset through `describe-bridge-support`. Verify its path and inspect the actual saved graph after two nodes, one connection, a move and a reload. The merged client includes preview behavior. Some integration tests return early without a host. Confirm the host was active before counting these results. The replacement requirements retire these behaviors.

## Windows and packaging

Extract a portable build before launching `Integritellent.exe`. Keep the adjacent UI, locales, libraries and templates together. For development with the Windows browser adapter use

```powershell
./scripts/fetch_cef.ps1
pnpm -C apps/ui install --frozen-lockfile
pnpm -C apps/ui test
pnpm -C apps/ui build
cmake --workflow --preset ninja-workflow-release-cef
python scripts/build_templates.py
cpack --preset ninja-package-release-cef
./scripts/package_smoke.ps1 -ZipPath (Get-ChildItem out/packages/*.zip | Sort-Object LastWriteTime -Descending | Select-Object -First 1).FullName
```

For a Windows failure look under `%APPDATA%\Integritellent\logs`. The JSON Lines action log identifies an event by time, kind, run and payload. Check the failing workflow's selfcheck output and the relevant session or environment ID. In Settings → Support inspect the proposed support bundle before sharing. Keep complete databases, full logs, snapshots, browsing details and credentials private.

## Documentation ownership

[Product](PRODUCT.md) describes the intended experience. [Architecture](ARCHITECTURE.md) owns system boundaries and links to the field references. [Interface](INTERFACE.md) owns design research and acceptance. [Technology](TECHNOLOGY.md) holds the sources and evidence for engineering choices. Update the owning page when a decision changes. Use Git history for superseded decisions and progress. Local `state.md` is ignored.
