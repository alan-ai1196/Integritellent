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

## P12 Agent API (v1)

P12 adds agent-facing endpoints on the same transport:

- `agent.getState`
- `agent.applyAction`
- `agent.subscribeEvents`
- `agent.replayActions`
- `agent.configureAudit`

### `agent.getState`

- Returns the same unified graph payload as `vnext.getState`
- Adds `agent_api_version: "v1"` and `state_scope: "full"`
- Supports optional read-audit logging (`audit_read` parameter or settings default)

### `agent.applyAction`

- Uses the same action schema as `vnext.applyAction`
- Every agent action is audit-logged (`kind: agent.action`) with action + result/error

### `agent.subscribeEvents`

- Poll-based stream over JSONL audit log with cursor
- Response includes:
  - `subscription_id`
  - `mode: "poll_jsonl_cursor"`
  - `cursor` / `next_cursor`
  - `events[]` (`seq` + `entry`)

### `agent.replayActions`

- Replays logged `agent.action` entries back into store actions
- Maintains old->new ID remap for node/edge creation actions during replay
- Supports replaying into an alternate workspace (`target_workspace_id`)

### `agent.configureAudit`

- Configures audit behavior:
  - custom log path (`log_path`)
  - state read logging (`audit_state_reads`)
  - optional user/collab event inclusion flags
- When custom path is set, logs are user-managed (`gc_managed: false`)

## P13 Collaboration API (v1)

P13 adds host-authoritative collaboration endpoints:

- `collab.hostStart`
- `collab.lanDiscover`
- `collab.pair`
- `collab.getState`
- `collab.setSitePolicies`
- `collab.requestEnvAccess`
- `collab.pushEvent`

### Pairing and discovery

- Host starts a session with a generated 6-digit pairing code.
- Discovery returns live host sessions (`lan_discovery` mode).
- Guest must provide matching pairing code before sync is enabled.

### Host authoritative sync

- `collab.pushEvent` accepts `navigate|scroll|link_click`.
- Host state is source-of-truth; blocked URLs (allow/deny list) are rejected.
- Env permissions default to `once+ro`.

### Env permission overlay

- Permission escalation supports `once|session|persist` and `ro|rw`.
- Without host confirmation, requests degrade to `once+ro`.
- Read-only guest writes are stored as guest overlay (`guest_overlay_urls`) and do not mutate host pane URL.

## P14 UI Settings Schema/I18n

P14 extends existing app settings IPC with locale/schema normalization:

- `app.getUiSettings`
  - returns `settings_schema_version`, `locale`, `supported_locales`
  - payload is normalized before response, and migrated values are persisted
- `app.setUiSettings`
  - accepts `locale`
  - runs schema normalization/migration before write
  - returns normalized `locale` + `settings_schema_version` when locale/schema changed

## Compatibility Strategy

- Legacy methods stay available in P1
- vNext methods run on the same persistent store
- Clients can migrate incrementally by switching reads/writes to `vnext.*`
