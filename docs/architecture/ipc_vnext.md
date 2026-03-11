# IPC vNext Reference

This document summarizes the active IPC direction for Second Desktop v1.

## Design Goals

- Unified state/actions for desktop graph runtime
- Explicit versioning and deterministic payloads
- Audit-friendly action boundaries
- No hidden compatibility behavior in new entry points

## Core Patterns

Current UI/native communication relies on method-based IPC calls over the CEF bridge.
Runtime method groups include:
- desktop state and action methods
- live pane operations
- environment management
- share/snapshot/storage operations
- plugin runtime methods
- agent and collaboration methods

## vNext Skeleton

The vNext contract family introduced:
- `vnext.getState`
- `vnext.applyAction`
- `vnext.subscribeEvents`

This establishes a normalized shape for state/action/event flow and future protocol upgrades.

## Agent API v1

Agent-focused endpoints support:
- full state read
- action submission
- event subscription
- replay support
- audit configuration

Agent actions are logged for traceability.

## Eventing Expectations

- deterministic action responses
- explicit error payloads
- event stream compatibility for audit and replay consumers
- `vnext.subscribeEvents` returns `mode = "poll_jsonl_cursor"` with `cursor`, `next_cursor`, and `events`
- `vnext.applyAction` appends `vnext.action` entries to `actions.jsonl` so graph consumers can poll incremental changes

## Migration and Compatibility

Legacy pathways were removed as part of refactor cleanup.
Current docs and CI gate focus on the single active path and legacy-symbol ban enforcement.
