# Command, Query, and Event Envelope

**Status**: Active draft
**Source of Truth**:
- `engine/contracts/envelope.h`
- `engine/contracts/action_envelope.h`
- `docs/contracts/ipc-contract-vnext.md`
- `docs/contracts/capability-plane.md`
- `docs/contracts/policy-decision.md`

**Audience**: Core maintainers, shell/runtime implementers, plugin authors, agent/runtime engineers, CI/tooling contributors

If this document conflicts with older mixed-language drafts or historical handler notes, this document wins.

## 1. Purpose

Integritellent uses one shared envelope model for three runtime-facing message families:

- command
- query
- event

The envelope exists to prevent the system from drifting back to ad hoc shell methods, ad hoc callback payloads, and parallel audit or replay formats.

This document defines:

- the shared envelope shape
- the responsibility boundary between command, query, and event
- required metadata semantics
- correlation and causation rules
- failure handling rules
- how envelopes relate to policy, audit, and replay

Method names and capability ids are not the source of truth here.
Those belong in `docs/contracts/ipc-contract-vnext.md` and capability-related documents.
This document defines the transport and metadata contract that those surfaces must share.

## 2. Goals

The shared envelope model must:

1. Provide one transport contract for shell, plugin, agent, collab, diagnostics, and system surfaces.
2. Preserve correlation across UI actions, runtime work, audit entries, and emitted events.
3. Support policy and audit attachment without each handler inventing private metadata shapes.
4. Allow both local runtime and future service-backed runtime paths to reuse the same message structure.
5. Keep domain names explicit while transport stays unified.

## 3. Non-Goals

This document does not:

- define every domain command or query name
- replace all in-process function calls
- define final discovery contracts
- define final storage governance rules
- define final plugin manifest schema details

Those concerns are separate contracts that compose with the envelope.

## 4. Message Families

### 4.1 Command

A command requests a state-changing operation or a potentially side-effecting action.

Typical properties:

- may fail
- may require permission/policy checks
- may require audit
- may emit one or more follow-up events
- may trigger storage governance or runtime orchestration

Examples in the current repository include:

- `world.action.apply`
- explicit domain commands such as `workspace.*`, `node.*`, `snapshot.*`, `audit.*`, `share.*`
- infrastructure commands such as `runtime.*`, `shell.*`, `system.*`, `diagnostics.*`

### 4.2 Query

A query requests current state or a computed read result.

Typical properties:

- must not be the authoritative write path
- may still require policy filtering or visibility decisions
- may still require audit when the subject contract demands it
- may return paging state, discovery reports, or current projections

Examples in the current repository include:

- `world.state.query`
- `workspace.*` domain queries
- `capability.query`
- `registry.listCapabilities`
- `system.*` and `diagnostics.*` read surfaces

### 4.3 Event

An event records that something happened or that a stream has emitted a fact.

Typical properties:

- emitted after a command or runtime transition
- may be stored, streamed, or replayed
- must preserve causation when derived from a command or another event
- may be filtered by actor/policy at subscription time, but filtering does not change the event contract

Examples in the current repository include:

- world action event envelopes
- runtime event stream query results
- audit-facing event payloads emitted from shared execution paths

## 5. Canonical Envelope Shape

At the core, the runtime envelope carries:

- `kind`
  - `command`
  - `query`
  - `event`
- `message_id`
- `message_name`
- `ts_ms`
- `source`
- `actor`
- `context`
- `target`
- `payload`
- `meta`
- `correlation_id` (optional but expected on user-visible/runtime-significant flows)
- `causation_id` (optional but required when this envelope is caused by another message)

The runtime implementation source of truth is `engine/contracts/envelope.h`.

This document defines the semantics of those fields.

## 6. Source and Actor

### 6.1 `source`

`source` identifies the transport or runtime surface that emitted the envelope.

It answers:

- which shell or runtime adapter produced this envelope
- which integration surface bridged the request into runtime semantics

`source` is not the same thing as actor identity.

### 6.2 `actor`

`actor` identifies who or what is considered the acting principal for policy and audit purposes.

The current policy model recognizes actors such as:

- `local_user`
- `local_agent`
- `local_plugin:<plugin_id>`
- `system`
- `remote_user`
- `remote_agent`

The actor semantics are defined by `docs/contracts/policy-decision.md`.

The envelope must preserve enough actor information for downstream audit, policy explanation, and replay correlation.

## 7. Context and Target

### 7.1 `context`

`context` provides the execution scope around a message.

Examples:

- `workspace_id`
- `env_id`
- `pane_id`
- `tab_id`
- `run_id`
- `view_id`
- paging or cursor context
- temporary scope or route context

`context` is not a free-form dump of every input field.
It should capture the runtime scope needed for tracing, audit interpretation, and downstream routing.

### 7.2 `target`

`target` identifies the primary entity or subject the message is acting on or reading.

Examples:

- node id
- edge id
- snapshot id
- workspace id
- capability id
- plugin command id
- settings subject id

The target should remain stable enough for diagnostics, audit views, and replay traces.

## 8. Correlation and Causation

### 8.1 `correlation_id`

`correlation_id` groups multiple related messages into one logical operation chain.

Examples:

- a UI action, the resulting command, and follow-up query refreshes
- a capability invoke plus nested runtime work
- a snapshot restore flow with multiple emitted events

The runtime should preserve incoming `correlation_id` where available instead of silently replacing it.

### 8.2 `causation_id`

`causation_id` links a message to the direct message that caused it.

Examples:

- an event emitted by a command should point back to the command `message_id`
- a nested follow-up command may point to the parent command or capability invoke

`correlation_id` groups a chain.
`causation_id` points to the immediate upstream cause.

Both matter.

## 9. Payload and Meta

### 9.1 `payload`

`payload` contains the domain-specific result or request content.

Examples:

- action result data
- query rows
- discovery items
- event body

The payload shape is surface-specific.
The envelope contract does not flatten domain payloads into one generic schema.

### 9.2 `meta`

`meta` carries transport/runtime metadata that does not belong in the domain payload.

Examples in the current repository:

- `infra_scope` for system/runtime/shell/diagnostics surfaces
- trace metadata
- contract version hints where transitional compatibility still exists
- runtime transport-specific notes

`meta` must not become a dumping ground for core domain truth.
If a field is required for policy, audit, or contract-level behavior across multiple surfaces, it likely belongs in the envelope proper or a dedicated contract, not as private `meta` trivia.

## 10. Success and Failure Rules

### 10.1 Command and Query Failure

Command and query surfaces may fail.
Failure must be represented without breaking the envelope contract.

Required behavior:

- the caller still receives a command/query envelope response shape
- failure details remain machine-readable
- correlation and target information are preserved
- the error path is auditable where the subject requires audit

### 10.2 Event Failure

Events are not request/response calls.
If an event cannot be emitted, that is a runtime failure in the producing path, not a reason to invent a different event schema.

## 11. Policy and Audit Integration

The envelope contract does not replace policy or audit contracts, but it is the transport substrate that keeps them composable.

Current rules:

- capability-backed execution must evaluate `PolicyDecision`
- audit-relevant execution must preserve actor/source/context/target/correlation data
- discovery and visibility filtering may hide items, but the resulting query response still returns a query envelope

The envelope must therefore remain stable across:

- shell commands
- capability invocation
- plugin command/context action routing
- settings read/write routing
- diagnostics and support flows

## 12. Replay and Diagnostics

The envelope model is designed to keep replay and diagnostics possible.

That does not mean every envelope is replayable by itself.
It means envelopes should preserve:

- identity (`message_id`)
- grouping (`correlation_id`)
- cause (`causation_id`)
- actor/source/context/target
- enough stable payload structure to reason about what happened

This is why ad hoc one-off handler payloads are architectural debt.
They break replay and diagnostics even if they “work” in one local UI path.

## 13. Current Repository Application

The current repository already applies the envelope model in several active paths:

- `world.action.apply` returns command envelopes and emits corresponding event/audit envelopes
- `world.state.query` returns query envelopes
- explicit domain command/query helpers in the UI unwrap shared envelopes rather than reading raw shell payloads
- capability discovery and capability invocation surfaces route through shared query/command envelopes
- workspace, snapshot, share, env, system, runtime, shell, and diagnostics helpers all use the shared transport pattern once migrated

Method inventories and current surface names belong in `docs/contracts/ipc-contract-vnext.md`.
This document intentionally does not duplicate those tables.

## 14. Migration Rule

When migrating an old shell method or capability path:

1. keep the domain or infrastructure name explicit
2. move transport to the shared command/query/event envelope
3. preserve correlation, target, and context
4. remove the old ad hoc payload path once the new envelope path is validated

Do not keep permanent dual transport paths.

## 15. Documentation Policy

This file is the source of truth for envelope semantics.

Other documents should:

- reference this file for shared transport semantics
- define only their surface-specific payloads or subject rules
- avoid re-defining command/query/event field semantics in parallel prose

Specifically:

- `docs/contracts/ipc-contract-vnext.md` owns current surface names
- `docs/contracts/capability-plane.md` owns capability-specific execution rules
- `docs/contracts/policy-decision.md` owns policy semantics
- this file owns the shared transport model
