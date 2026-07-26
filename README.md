<div align="center">

# Integritellent

**An infinite, auditable browser desktop — every pane, link, and action modeled as a graph you own.**

[![core-headless](https://github.com/alan-ai1196/Integritellent/actions/workflows/core-headless.yml/badge.svg)](https://github.com/alan-ai1196/Integritellent/actions/workflows/core-headless.yml)
[![cef-shell-e2e](https://github.com/alan-ai1196/Integritellent/actions/workflows/e2e.yml/badge.svg)](https://github.com/alan-ai1196/Integritellent/actions/workflows/e2e.yml)
[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)
![React 18](https://img.shields.io/badge/React-18-61DAFB?logo=react&logoColor=black)
![CEF 138](https://img.shields.io/badge/CEF-138%20%2F%20Chromium%20138-4285F4?logo=googlechrome&logoColor=white)
![SQLite](https://img.shields.io/badge/SQLite-WAL-003B57?logo=sqlite&logoColor=white)

</div>

---

Integritellent is a **workspace-first browser desktop** for reliable, auditable web work. Instead of a strip of tabs, you get an **infinite camera-driven desktop**: panes, folders, and reference edges live as nodes in a world graph, every mutation travels through one typed command/query/event envelope, and every action is replayable from an audit log.

The current product baseline is **Second Desktop v1**.

## Why

- **Deterministic workflows over opaque automation** — actions are explicit domain commands, not hidden shell state.
- **Strong local ownership** — your workspace is a local SQLite database plus typed share containers. No cloud required.
- **Reproducible, audited actions** — plugin, agent, and collaboration surfaces all pass through one capability + policy plane with audit trails.
- **Safe defaults with bounded capabilities** — environment isolation, storage governance, and policy decisions are enforced by default.

See [`VISION.md`](VISION.md) and [`docs/philosophy/design-philosophy.md`](docs/philosophy/design-philosophy.md) for the full thesis.

## Highlights

| Area | What you get |
|---|---|
| 🗺️ **Infinite desktop** | Camera pan/zoom (WASD, drag, zoom-at-cursor), edge-aware hit testing, world-coordinate pane placement |
| 🧩 **Unified graph model** | Panes, folders, and edges are `desktop_nodes` / `desktop_edges` — one truth model, no tab/pane dual stack |
| 🔀 **URL-scheme routing** | `app://` internal panes, `plugin://` plugin panes, `http(s)://` live web panes — the scheme *is* the routing contract |
| 🎛️ **Command Dock** | `Ctrl/Cmd+K` — strict prefix match, MRU ranking, URL/search handling |
| 🔒 **Environment isolation** | Per-environment CEF `RequestContext` separation with persisted pane bindings |
| 📦 **Share & templates** | Typed `.integrishare` containers and template zips with selective import and conflict policies |
| 🧮 **Storage governance** | Category accounting, quotas, GC policy, and an explicit degradation mode |
| 🔌 **Plugins & agents** | Manifest-governed plugin surfaces and agent read/apply/subscribe APIs with audit + replay |
| ✅ **Selfcheck gates** | 27+ runner selfchecks run as release gates in CI, not optional tests |

## Architecture

Integritellent is defined by a **world-kernel-first contract stack**, not by any single UI. The kernel owns product truth; shells own interaction only.

```mermaid
flowchart LR
    subgraph Kernel["World Kernel (engine/*)"]
        direction TB
        C["Contracts<br/>envelopes · capability descriptors<br/>discovery reports"]
        P["Policy<br/>subjects · decisions"]
        S["Store<br/>SQLite · WAL · migrations"]
        R["Runtime<br/>audit · share · snapshot<br/>storage governance"]
    end

    subgraph Shells["Shells (shells/*)"]
        direction TB
        CEF["cef-shell<br/>Windows · CEF 138 · reference shell"]
        HL["headless-shell<br/>default validation host"]
        SW["swift-shell<br/>Apple-native · opt-in"]
    end

    UI["React 18 UI<br/>(apps/ui)"]

    UI -- "typed envelope helpers" --> CEF
    CEF -- "command / query / event" --> Kernel
    HL --> Kernel
    SW -- "bridge host" --> Kernel
```

- **World kernel** (`engine/*`) — domain objects, state transitions, command/query/event shapes, policy, storage classes, share/snapshot semantics. Never includes CEF or `windows.h`.
- **Shells** (`shells/*`) — rendering, input, host integration. The CEF shell is the reference shell; a headless shell is the default validation host; a SwiftPM shell bootstrap targets macOS.
- **UI** (`apps/ui`) — React 18 + TypeScript + Vite, loaded from `app://ui/`, speaking only typed envelope contracts over the native bridge.

Deep dives: [`docs/architecture/world-kernel-and-shell-architecture.md`](docs/architecture/world-kernel-and-shell-architecture.md) · [`docs/architecture/second_desktop_v1.md`](docs/architecture/second_desktop_v1.md) · [`docs/contracts/command-query-event-envelope.md`](docs/contracts/command-query-event-envelope.md)

## Getting Started

### Prerequisites

| Tool | Version |
|---|---|
| CMake | ≥ 3.25 |
| Ninja | any recent |
| PowerShell | 7 (`pwsh`) |
| vcpkg | checkout with `VCPKG_ROOT` set |
| MSVC | Developer environment for direct commands (wrappers can bootstrap it) |
| Node + pnpm | for the UI (`apps/ui`) |

### Build — default core/headless lane (no CEF needed)

```powershell
cmake --preset ninja-release
cmake --build --preset ninja-build-release
ctest --preset ninja-test-release
ctest --preset ninja-selfcheck-release

# or the whole workflow in one shot
cmake --workflow --preset ninja-workflow-release
```

### Build — optional CEF shell lane (the desktop app)

```powershell
./scripts/fetch_cef.ps1
pnpm -C apps/ui install --frozen-lockfile
pnpm -C apps/ui build
cmake --workflow --preset ninja-workflow-release-cef
```

### Run

```powershell
out/build-cef/bin/Release/Integritellent.exe
```

Then press `Ctrl+K`, run **New Pane**, and start arranging your desktop.

### Package (Windows portable)

```powershell
python scripts/build_templates.py
cpack --preset ninja-package-release-cef
./scripts/package_smoke.ps1 -ZipPath out/packages/integritellent-v<version>-windows-x64-portable.zip
```

> **Wrappers:** every command above also has a thin PowerShell wrapper (`./scripts/configure.ps1`, `build.ps1`, `test.ps1`, `selfcheck.ps1`, `workflow.ps1`, `package.ps1`) that prints the canonical command it runs and bootstraps MSVC automatically.

## Verification & CI

Two GitHub Actions lanes gate every change:

- **`core-headless`** (default) — Windows/macOS/Linux matrix, no CEF: builds `IntegritellentRunnerCore`, runs unit tests, 13 core selfchecks, and 6 boundary/policy gates (CEF-leak ban in `engine/*`, path ownership, build-graph consistency, …).
- **`cef-shell-e2e`** (opt-in shell lane) — Windows CEF build, UI + native-bridge tests, 14 shell selfchecks (camera, lifecycle, dock, quick-resume, single-instance, …), portable package smoke.

Run any selfcheck locally, e.g.:

```powershell
out/build-cef/bin/Release/IntegritellentRunner.exe --desktop-camera-selfcheck --out-dir=out/selfcheck/desktop_camera
```

## Repository Layout

```
engine/          world kernel: contracts, policy, store, runtime, util
shells/          cef-shell (reference), headless-shell (validation), swift-shell (opt-in)
apps/ui/         React 18 + TypeScript + Vite shell UI
tools/           shell-free runners (IntegritellentRunnerCore)
tests/unit/      engine unit tests (ctest label: unit)
docs/            architecture, contracts, philosophy, remediation
scripts/         thin PowerShell wrappers + CI helpers
templates/       starter template payloads
```

## Documentation

| Topic | Doc |
|---|---|
| Architecture split (kernel vs shell) | [`docs/architecture/world-kernel-and-shell-architecture.md`](docs/architecture/world-kernel-and-shell-architecture.md) |
| Second Desktop v1 baseline | [`docs/architecture/second_desktop_v1.md`](docs/architecture/second_desktop_v1.md) |
| Envelope contract | [`docs/contracts/command-query-event-envelope.md`](docs/contracts/command-query-event-envelope.md) |
| Runtime IPC surfaces | [`docs/contracts/ipc-contract-vnext.md`](docs/contracts/ipc-contract-vnext.md) |
| Capability & policy plane | [`docs/contracts/capability-plane.md`](docs/contracts/capability-plane.md) |
| Plugin system | [`docs/PLUGIN_SYSTEM.md`](docs/PLUGIN_SYSTEM.md) |
| Share & template formats | [`docs/SHARE_TEMPLATE.md`](docs/SHARE_TEMPLATE.md) |
| CI & selfcheck gates | [`docs/CI.md`](docs/CI.md) |
| Troubleshooting | [`docs/TROUBLESHOOTING.md`](docs/TROUBLESHOOTING.md) |
| Support bundles | [`docs/SUPPORT.md`](docs/SUPPORT.md) |

## Contributing

1. Keep kernel truth in `engine/*`, interaction in `shells/*` — the boundary gates in CI enforce this mechanically.
2. New behavior starts from the contract docs; shells consume contracts, they don't fork them.
3. `ctest --preset ninja-test-release` must stay green; selfchecks are release gates.
4. `state.md` is local execution state — never commit it.

## License

[Apache-2.0](LICENSE)
