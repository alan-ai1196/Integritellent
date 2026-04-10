# Headless Shell

**Status**: Active draft
**Source of Truth**:
- `docs/architecture/build-graph-decoupling.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`

This document defines the current headless shell that supports core/runtime validation without a browser engine.

## 1. Purpose

The headless shell exists so that core/runtime/storage/policy work can keep moving when the reference CEF shell is unavailable or intentionally disabled.

It is not a mock directory.
It is a real minimal shell implementation over the same shell-api contracts used by the CEF path.

## 2. Current Components

The current implementation lives under `shells/headless-shell/*`:

- `headless_browser_surface.h/.cc`
  - `IBrowserSurface` implementation
  - keeps in-memory navigation history
  - provides deterministic devtools-like responses
- `headless_live_browser_host.h/.cc`
  - `LiveBrowserHost` implementation for `LiveBrowserManager`
  - creates and tracks headless browser surfaces
- `headless_task_runner.h/.cc`
  - `ITaskRunner` implementation
  - runs queued immediate and delayed work on a deterministic worker thread
- `headless_shell_services.h/.cc`
  - `IWindowHost`
  - `IFilePicker`
  - `IExternalOpen`
  - `ITaskRunner`
  - `IShellServices`

## 3. Current Behavior

The headless shell currently supports:

- deterministic file picker results
- deterministic external open/reveal/open-url recording
- deterministic immediate and delayed task execution through `ITaskRunner`
- deterministic live browser attachment/navigation/back/forward/reload/stop
- deterministic devtools-style responses for:
  - `Runtime.evaluate`
  - `Page.captureScreenshot`
  - `Page.captureSnapshot`
  - `Accessibility.getFullAXTree`

This is enough to validate the shell-api seam and to support future migration of non-CEF runner logic.

## 4. Current Selfcheck

`IntegritellentRunnerCore` now exposes:

- `--headless-shell-selfcheck`

The selfcheck validates:

- `HeadlessShellServices` file picker / external open / window host behavior
- `HeadlessTaskRunner` immediate and delayed dispatch behavior
- `HeadlessLiveBrowserHost` integration with `LiveBrowserManager`
- live browser attach, navigate, back, forward, reload, stop, detach
- devtools-style responses from the headless browser surface

The selfcheck is now executed from:

- `IntegritellentRunnerCore`

That means the repository already has a real no-CEF runner executable for the migrated selfcheck subset.

The current core runner set also includes other no-CEF checks alongside headless shell:

- plugin normalization
- capability registry
- policy decision
- storage GC
- env isolation

## 5. What This Does Not Do Yet

The current headless shell is intentionally minimal.
It does not yet provide:

- a separate event loop target
- a full replacement for CEF request-context/browser-lifecycle integration checks

Those remain future decoupling steps.

What already exists now:

- a dedicated no-CEF runner executable: `IntegritellentRunnerCore`
- a cross-platform default CI lane: `.github/workflows/core-headless.yml`
- a Ninja-only shell-off configure/build path driven by:
  - `cmake --workflow --preset ninja-workflow-release`
  - `scripts/configure.ps1` / `scripts/build.ps1`
  - `scripts/windows_msvc_bootstrap.ps1` on Windows when MSVC env is not preloaded
  - `CMakePresets.json`

## 6. Boundary Rule

Headless shell must continue consuming:

- `engine/shell_api/*`
- world/kernel contracts
- command/query/event envelopes
- capability/policy/runtime/storage contracts

It must not fork those contracts or introduce a parallel runtime model.

The purpose of headless shell is validation portability, not semantic divergence.
