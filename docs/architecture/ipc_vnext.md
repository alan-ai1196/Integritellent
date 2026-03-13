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

`vnext.getState` returns a versioned graph snapshot envelope with `ok`,
`contract_version = "vnext-1"`, `workspace_id`, `workspaces`, `nodes`, `edges`,
`folder_items`, and `legacy_mappings`. `agent.getState` preserves the same state payload and
adds agent-only query metadata (`agent_api_version = "v1"`, `state_scope = "full"`) rather
than introducing a separate graph shape.
`agent.getState` also preserves the same workspace-selection and empty-state semantics as
`vnext.getState`; the agent wrapper should only add metadata and optional read-audit side effects.
That includes the full empty collection shape: successful responses still return empty
`workspaces`, `nodes`, `edges`, `folder_items`, and `legacy_mappings` collections.

When `workspace_id` is omitted, migrated state reads select the active workspace in this order:
explicit request, persisted `last_workspace_id` from `ui_settings.json`, default workspace, then the
first workspace in the list. If no workspace exists yet, the payload remains successful and returns `workspace_id = null`
with empty `workspaces`/`nodes`/`edges`/`folder_items`/`legacy_mappings` collections.
That same successful empty-state behavior still applies when a caller explicitly requests a missing
`workspace_id` before any workspace exists.
It also applies when a caller passes an explicit `ui_settings.json` path that does not exist yet;
empty-database reads should still resolve to the normal successful empty-state shape.
That same empty-state result should hold even when the caller also provides an explicit missing
`workspace_id` alongside that missing settings path.
It also applies when `ui_settings.json` names a persisted `last_workspace_id` but the database is
still empty: migrated reads should keep returning the normal successful empty-state shape.
That same empty-state result should hold even when the caller also provides an explicit missing
`workspace_id` alongside that dangling persisted selection.
The same is true when that persisted `last_workspace_id` is an empty string in an empty database;
the query should still resolve to the normal successful empty-state shape.
That same empty-state result should hold even when the caller also provides an explicit missing
`workspace_id`; neither input should synthesize a selection in an empty database.
Likewise, a non-string persisted `last_workspace_id` in an empty database should still be ignored
and resolve to the normal successful empty-state shape.
That same empty-state result should hold even when the caller also provides an explicit missing
`workspace_id` alongside that non-string persisted value.
The same is true for malformed `ui_settings.json` in an empty database; migrated reads should still
return the normal successful empty-state shape instead of failing.
That same empty-state result should hold even when the caller also provides an explicit missing
`workspace_id` alongside malformed settings input.
When no default workspace exists, both `vnext.getState` and `agent.getState` should fall back to the
first workspace in storage order rather than returning `null` or a dangling selection.
That same precedence still applies in no-default scenarios: a persisted `last_workspace_id` should
win before the first-workspace fallback is used.
An explicit valid `workspace_id` still has the highest priority there too; it should win even when
the only alternative would have been the first-workspace fallback.
That remains true even when a valid persisted `last_workspace_id` is present in `ui_settings.json`:
an explicit request should still win.
If an explicit `workspace_id` is provided but does not exist anymore, migrated state reads also
fall back to the same default-workspace / first-workspace chain instead of returning a dangling selection.
That missing-request fallback stays consistent in no-default workspace sets too: when no persisted
selection applies, both endpoints still land on the first workspace in storage order.
Even if `ui_settings.json` contains a valid persisted `last_workspace_id`, a missing explicit request
still stays on that default/first fallback path instead of re-consulting persisted selection.
The same first-workspace fallback still applies there when a caller provides an explicit
`ui_settings.json` path that does not exist.
An explicit valid `workspace_id` still wins over that missing-settings-path case; the request should
be honored before any first-workspace fallback is considered.
If that explicit `workspace_id` is missing too, the same no-default + missing-settings-path branch
should still resolve to the first workspace in storage order instead of failing or synthesizing a
selection.
The same is true for invalid persisted settings in no-default workspace sets: empty-string,
non-string, malformed, or dangling `last_workspace_id` values should all be ignored so both
endpoints still land on the first workspace in storage order.
Those invalid persisted values still do not outrank an explicit request in no-default sets: a valid
`workspace_id` should win even when `last_workspace_id` is an empty string.
If that explicit request is missing too, the same no-default + empty-string-settings branch should
still resolve to the first workspace in storage order.
The same request-first rule still applies there when `last_workspace_id` is present but non-string.
If that explicit request is missing too, the same no-default + non-string-settings branch should
still resolve to the first workspace in storage order.
That same request-first rule still applies there when `last_workspace_id` is dangling.
If that explicit request is missing too, the same no-default + dangling-settings branch should
still resolve to the first workspace in storage order.
The same request-first rule still applies there when `ui_settings.json` itself is malformed.
If that explicit request is missing too, the same no-default + malformed-settings branch should
still resolve to the first workspace in storage order.
If `ui_settings.json` is missing or malformed, migrated state reads ignore it and continue with the
default-workspace / first-workspace fallback chain instead of failing the query.
That includes populated workspace sets too: if a caller passes an explicit `ui_settings.json` path
that does not exist, both endpoints should still resolve to the default workspace when one exists.
If that same populated query also includes an explicit-but-missing `workspace_id`, both endpoints
should keep following the default-workspace fallback instead of failing or reviving a stale
selection.
If the populated query instead carries a valid explicit `workspace_id`, that request should still
win over the missing-settings-path fallback and return the requested workspace.
If `ui_settings.json` contains an empty-string or non-string `last_workspace_id`, migrated state reads
also ignore that invalid value and continue with the same default-workspace / first-workspace fallback chain.
Those invalid persisted values do not weaken explicit-request precedence: a valid `workspace_id`
should still win even if `ui_settings.json` currently contains an empty-string `last_workspace_id`.
If that explicit request is missing too, the same populated + empty-string-settings branch should
still resolve to the default workspace when one exists.
The same request-first rule still applies when `last_workspace_id` is present but non-string.
If that explicit request is missing too, the same populated + non-string-settings branch should
still resolve to the default workspace when one exists.
If `ui_settings.json` names a `last_workspace_id` that no longer exists, migrated state reads also
ignore that dangling value and fall back to the same default-workspace / first-workspace chain.
That dangling persisted value also does not outrank an explicit request: a valid `workspace_id`
should still be honored before any fallback is considered.
If that explicit request is missing too, the same populated + dangling-settings branch should
still resolve to the default workspace when one exists.
The same request-first rule still applies when `ui_settings.json` itself is malformed.
If that explicit request is missing too, the same populated + malformed-settings branch should
still resolve to the default workspace when one exists.
Those invalid-settings fallbacks apply symmetrically to both `vnext.getState` and `agent.getState`
in populated workspace sets; the agent wrapper should not introduce different selection behavior.

`agent.getState` may emit an `agent.state_read` audit record containing `workspace_id`,
`node_count`, and `edge_count`. The read-audit decision is deterministic: an explicit `audit_read`
 request overrides settings, otherwise the persisted `audit_state_reads` default is used.
When no default workspace exists and the read omits `workspace_id`, that audit payload should log
the first workspace selected by the no-default fallback chain.
If `ui_settings.json` supplies a valid persisted `last_workspace_id` in that same no-default
workspace set, the read-audit payload should mirror that persisted-selected workspace before any
first-workspace fallback is used.
That same persisted-selection input still does not outrank an explicit valid `workspace_id`; the
read-audit payload should keep mirroring the request-first workspace when both are present.
If the caller instead points at an explicit `ui_settings.json` path that does not exist in that
same no-default workspace set, the read-audit payload should stay on the first-workspace fallback
rather than failing or synthesizing a selection.
If that same no-default read also carries a valid explicit `workspace_id`, the read-audit payload
should still mirror that request-first selection even though the settings path itself does not
exist.
When no default workspace exists and an explicit `workspace_id` fails to resolve, that audit
payload should follow the same first-workspace fallback as the returned state.
If that no-default populated read instead carries a valid explicit `workspace_id`, the read-audit
payload should mirror that request-first selection before any first-workspace fallback is used.
That remains true even when the same read also points at a `ui_settings.json` path that does not
exist.
It should stay equally true when that persisted `last_workspace_id` is present but an empty
string.
The same first-workspace fallback should also be reflected when that persisted `last_workspace_id`
is present but non-string.
That same first-workspace fallback should still be reflected even when a valid persisted
`last_workspace_id` is also present but the explicit request itself fails to resolve.
It should remain just as true when the persisted `last_workspace_id` points at a workspace that no
longer exists.
The same fallback should also survive malformed `ui_settings.json` input in that no-default,
missing-request path.
In populated workspace sets with a default workspace, a missing explicit request should likewise be
reflected in the read-audit payload as the default-workspace fallback with zero node/edge counts.
That same default-workspace fallback should also be reflected when the read points at an explicit
`ui_settings.json` path that does not exist.
The same remains true when both the explicit `workspace_id` request and that settings path fail to
resolve; the read-audit payload should still follow the default-workspace fallback.
If the populated read instead carries a valid explicit `workspace_id`, the read-audit payload
should mirror that request-first selection even when the settings path does not exist.
That same default-workspace fallback should also be reflected when `ui_settings.json` exists but
stores an empty-string `last_workspace_id`.
If the populated read instead carries a valid explicit `workspace_id`, the read-audit payload
should keep mirroring that request-first selection even when `last_workspace_id` is an empty
string.
The same default-workspace fallback should also be reflected when that persisted `last_workspace_id`
exists but is non-string.
If the populated read instead carries a valid explicit `workspace_id`, the read-audit payload
should keep mirroring that request-first selection even when `last_workspace_id` is present but
non-string.
That same default-workspace fallback should also be reflected when persisted `last_workspace_id`
points at a workspace that no longer exists.
If the populated read instead carries a valid explicit `workspace_id`, the read-audit payload
should keep mirroring that request-first selection even when `last_workspace_id` points at a
workspace that no longer exists.
The same default-workspace fallback should also be reflected when `ui_settings.json` itself is
malformed.
If the populated read instead carries a valid explicit `workspace_id`, the read-audit payload
should keep mirroring that request-first selection even when `ui_settings.json` itself is
malformed.
When the populated read omits `workspace_id` and a default workspace exists, the read-audit
payload should likewise log that default-selected workspace with zero node/edge counts.
If `ui_settings.json` instead supplies a valid persisted `last_workspace_id`, that populated
read-audit payload should log the same persisted-selected workspace before any default-workspace
fallback is considered.
If that populated read also carries a valid explicit `workspace_id`, the read-audit payload should
still mirror that request-first selection even when persisted `last_workspace_id` is valid.
That same fallback should remain stable when both a requested `workspace_id` is missing and the
persisted `last_workspace_id` is an empty string.
The same fallback should remain stable when the requested `workspace_id` is missing and that
persisted `last_workspace_id` is present but non-string.
That same fallback should remain stable when the requested `workspace_id` is missing and the
persisted `last_workspace_id` points at a workspace that no longer exists.
The same fallback should remain stable when the requested `workspace_id` is missing and
`ui_settings.json` itself is malformed.
Empty `agent.getState` reads should keep that audit payload shape stable as well, with
`workspace_id = null` and zero node/edge counts instead of omitting fields or failing.
That stability also applies when the empty read came through an explicit-but-missing
`ui_settings.json` path rather than the default no-settings path.
It also applies when `ui_settings.json` exists but contains an empty-string `last_workspace_id`; the
empty read audit payload should stay on the same null/zero shape.
The same stable null/zero payload should also be preserved when `last_workspace_id` is present but
non-string.
It should remain just as stable when `last_workspace_id` points at a workspace that no longer exists.
The same empty read audit shape should also survive malformed `ui_settings.json` input.
That same stable payload should also be emitted when the caller explicitly requests a missing
`workspace_id` against an otherwise-empty database.
That remains true even when the same empty read also passes an explicit `ui_settings.json` path that
does not exist.
It should stay equally stable when the missing explicit request is paired with an empty-string
persisted `last_workspace_id`.
The same should hold when that persisted `last_workspace_id` is present but non-string.
It should remain just as stable when the missing explicit request is paired with a dangling
persisted `last_workspace_id`.
The same stable payload should also survive when the missing explicit request is paired with
malformed `ui_settings.json` content.
Explicit `audit_read = false` should still suppress that audit emission even for otherwise-audited
empty reads.
Conversely, explicit `audit_read = true` should still opt an empty read into the same stable null/zero
payload even when empty-read auditing is disabled by default.

`vnext.applyAction` accepts an `action` object with a required `type` and an optional
`correlation_id`. When provided, the same `correlation_id` is echoed in the action result and in
the emitted `vnext.action` audit/event payload so polling consumers can correlate requests,
responses, and incremental events without inventing side channels.

## Agent API v1

Agent-focused endpoints support:
- full state read
- action submission
- event subscription
- replay support
- audit configuration

`agent.applyAction` reuses the same graph action shape as `vnext.applyAction`, including optional
`correlation_id` echoing in audit/result payloads, so audit and replay consumers can trace agent
mutations without a separate action dialect.

## Eventing Expectations

- deterministic action responses
- deterministic state/query envelopes for `vnext.getState` / `agent.getState`
- explicit error payloads
- event stream compatibility for audit and replay consumers
- migrated action results are versioned with `contract_version = "vnext-1"`
- migrated state/query results are also versioned with `contract_version = "vnext-1"`
- migrated audit/event envelopes should stay self-consistent: `ok = true` on successful events and `action.type` should match `result.action_type`
- `vnext.subscribeEvents` returns `mode = "poll_jsonl_cursor"` with `cursor`, `next_cursor`, and `events`
- `vnext.applyAction` appends `vnext.action` entries to `actions.jsonl` so graph consumers can poll incremental changes
- `correlation_id` is optional but, when present on an action, is mirrored on the response payload and top-level event payload for traceability
- when `correlation_id` is omitted, migrated audit/result payloads should also omit it instead of synthesizing placeholder values

## Migration and Compatibility

Legacy pathways were removed as part of refactor cleanup.
Current docs and CI gate focus on the single active path and legacy-symbol ban enforcement.
