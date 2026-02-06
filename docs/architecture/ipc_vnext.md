# IPC vNext (vnext-1)

This document defines the vNext IPC skeleton introduced in P1.

## Goals

- Versioned IPC for unified desktop node model
- Backward compatibility with legacy APIs during migration
- Stable entry points for future agent/collab/event-stream features

## Transport

- Current transport remains CEF message router (`window.nativeBridge.call`)
- vNext methods are namespaced under `vnext.*`

## Methods

## `vnext.getState`

Returns unified graph state for one workspace:

- `workspaces[]`
- `workspace_id`
- `nodes[]` (`desktop_nodes`)
- `edges[]` (`desktop_edges`)
- `folder_items` keyed by folder node id
- `legacy_mappings[]`

Response metadata:

- `contract_version: "vnext-1"`
- `compat_mode: "dual-stack"`

## `vnext.applyAction`

Action dispatcher (P1 skeleton) supports:

- `node.create`
- `node.update`
- `node.delete`
- `edge.create`
- `edge.delete`

Common response fields:

- `ok`
- `contract_version`
- `action_type`

## `vnext.subscribeEvents`

P1 skeleton for event streaming contract negotiation:

- Returns `subscription_id`
- Declares `mode: "poll_stub"`
- Returns empty `events[]`

Streaming transport and replay cursors are expanded in later phases.

## Compatibility Strategy

- Legacy methods stay available in P1
- vNext methods run on the same persistent store
- Clients can migrate incrementally by switching reads/writes to `vnext.*`

