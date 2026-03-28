# Swift Shell Architecture

## Purpose

`swift-shell` is the planned native shell for Apple platforms.
It is expected to eventually host the same world-kernel, contracts, policy, runtime, storage, and sync semantics as the current reference shell, but through an Apple-native UI/application stack instead of CEF.

## Current State

This directory is intentionally a placeholder.

What exists now:

- shell planning notes
- explicit repository location
- linkage to the current shell-api and contract stack

What does not exist yet:

- Swift executable target
- Apple-native window/browser embedding code
- production shell services implementation

## Contract Boundary

When implemented, `swift-shell` must consume:

- `engine/shell_api/*`
- command/query/event envelopes
- capability descriptors and policy decisions
- storage and share/snapshot contracts

It must not create:

- a parallel runtime model
- a parallel policy model
- shell-specific domain truth

## Expected Responsibilities

The future Apple-native shell is expected to own:

- window and scene lifecycle
- native file picker / external open / system integration
- pane and shell presentation
- host services required by `engine/shell_api/*`

It is not expected to own:

- world-kernel truth
- capability semantics
- storage or policy truth

## Why There Is No Build Target Yet

The current build graph work is still focused on:

- cross-platform default no-shell builds
- Ninja-only official workflows
- headless shell as the default validation host
- optional CEF shell cleanup

Adding a fake Swift target now would create noise without providing real validation value.
The placeholder exists so that future Apple-native shell work has an explicit, documented home in the repository.
