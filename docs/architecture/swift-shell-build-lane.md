# Swift Shell Build Lane

## Purpose

This document defines the repository-level build lane for `swift-shell`.

The lane exists to make the Apple-native shell real and buildable without changing the default build truth:

- default development remains `out/build-core`
- headless/core remains the default validation lane
- CEF remains an explicit Windows shell lane
- `swift-shell` is an explicit Apple-only opt-in lane

## Current rule

`swift-shell` is built through SwiftPM and surfaced into the repo build graph through an opt-in CMake target.

The current target graph is:

- `integri_swift_shell`
  - invokes `swift build --package-path shells/swift-shell`
- `IntegritellentSwiftShellBridgeHost`
  - shell-owned C++ bridge host executable for flat JSON query transport
  - built as a dependency of the Swift shell lane
- `integri_swift_shell_tests`
  - invokes `swift test --package-path shells/swift-shell`
  - only created when `BUILD_TESTING=ON`

This keeps the shell lane explicit without dragging Swift shell requirements into the default core build.

## Presets

The opt-in presets are:

- `ninja-debug-swift-shell`
- `ninja-release-swift-shell`
- `ninja-build-debug-swift-shell`
- `ninja-build-release-swift-shell`
- `ninja-workflow-debug-swift-shell`
- `ninja-workflow-release-swift-shell`

These presets are gated to Apple hosts only.

## Commands

Direct SwiftPM:

```bash
swift build --package-path shells/swift-shell
swift test --package-path shells/swift-shell
```

Repo-integrated lane:

```bash
cmake --preset ninja-release-swift-shell
cmake --build --preset ninja-build-release-swift-shell
```

PowerShell wrappers:

```powershell
./scripts/configure.ps1 -Preset ninja-release-swift-shell
./scripts/build.ps1 -Preset ninja-build-release-swift-shell
```

## Boundary rules

- The lane must remain opt-in.
- The lane must remain Apple-only.
- The lane must not alter default `ninja-release` semantics.
- The lane must not require CEF.
- The lane must not pull Swift shell state or semantics into `engine/*`.

## Current status

Phase 1 landing provides:

- buildable SwiftPM package
- repo-visible opt-in target and presets
- smoke tests for codec/request-builder/tool-definition scaffolds
- a bridge-host executable that exposes real shared queries through a subprocess seam
- a bridge-host executable that can bootstrap a workspace and dispatch supported `world.action.apply` node writes

It does not yet provide:

- CI as a default lane
- a complete production kernel transport
- app-bundle packaging or notarization flow
