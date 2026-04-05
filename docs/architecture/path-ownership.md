# Path Ownership

**Status**: Active  
**Source of Truth**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/build-graph-decoupling.md`
- `docs/contracts/command-query-event-envelope.md`

If this document conflicts with older remediation notes or historical reviews, this document wins for repository path ownership.

## 1. Purpose

Integritellent is no longer allowed to treat `src/*` as the default location for every kind of implementation.
Path ownership is part of the architecture contract, not a style preference.

The rule is simple:

- kernel truth belongs in `engine/*`
- shell implementations belong in `shells/*`
- application or tool entrypoints belong in `apps/*` or `tools/*`
- `src/*` is in shrink-only transition mode

## 2. Ownership Rules

### 2.1 `engine/*`

`engine/*` owns:

- contracts
- policy
- runtime descriptors
- storage abstractions
- sync logic
- shell-agnostic services

`engine/*` must not:

- include CEF headers
- include `windows.h`
- include `shells/*`
- expose shell-owned types in public headers

If a feature needs host cooperation, it must cross into shell land through shell-facing abstractions such as `engine/shell_api/*`.

### 2.2 `shells/*`

`shells/*` owns:

- CEF implementation details
- Win32 host window code
- browser process / renderer process entrypoints
- shell-specific callback glue
- shell-specific task runners
- shell-specific packaging helpers

`shells/*` may depend on:

- CEF
- Win32
- future shell-specific SDKs such as Swift / Apple frameworks

`shells/*` must not define product truth.
It may orchestrate and adapt, but it must consume:

- engine contracts
- shell API abstractions
- shared runtime services

### 2.3 `apps/*` and `tools/*`

`apps/*` and `tools/*` own:

- shell-free runners
- developer tools
- packaging or operational entrypoints
- composition roots that assemble engine modules and shells

They may orchestrate, but they must not become new generic dumping grounds for kernel logic.

### 2.4 `src/*`

`src/*` is now a transition zone, not a destination.

Allowed in the current transition:

- shell-free services that have not yet been relocated to `engine/*`
- shell-free storage/audit/util code that is being migrated module-by-module
- shell-free runner support that will move into `apps/*` or `tools/*`

Forbidden from this point forward:

- new CEF shell implementation under `src/*`
- new Win32 host implementation under `src/*`
- new business/runtime logic in `src/*` when an `engine/*` module is the right owner

The retired path set already includes:

- `src/app/cef/*`
- `src/app/win/*`
- `src/app/main.cc`
- `src/runner/main.cc`
- `src/bridge/devtools_client.*`

These must not return.

## 3. Transitional Reality

The repository still contains transitional ownership under:

- `src/store/*`
- `src/audit/*`
- `src/util/*`
- the remaining shell-aware subset of `src/app/*`
- the remaining shell-free subset of `src/integrations/*`
- `src/bridge/*`

This is temporary.
It does not weaken the ownership contract above.

The current migration priority is:

1. eliminate shell/platform dependencies from remaining `src/*` files
2. move shell-free business/runtime/storage code into `engine/*`
3. keep `tools/*` and `apps/*` as the only valid homes for shell-free runners and tooling
4. keep `shells/cef-shell/*` as the only CEF implementation root

## 4. CI Enforcement

The repository must enforce path ownership mechanically.

At minimum:

- `engine/*` bans:
  - CEF includes
  - raw `Cef*` types
  - `windows.h`
  - `shells/*` includes
- core/headless lanes ban:
  - `windows.h` inside core runner sources
  - CEF zip/archive helpers inside core-owned paths
- retired `src/*` shell paths must stay absent
- build graph checks must reject shell-owned sources drifting back into core targets

## 5. Current Source Of Truth For Browser Shell

The active browser shell is now expected to live under:

- `shells/cef-shell/*`
- `shells/cef-shell/win/*`

That includes:

- router
- browser/renderer entrypoints
- client handlers
- CEF scheme handlers
- callback handlers
- DevTools client
- Win32 host window

This is now the canonical ownership shape for the optional CEF lane.
