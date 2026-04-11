# World Service Evolution

**Status**: Active draft
**Source of Truth Inputs**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/graph-asset-lifecycle.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/structured-data-authority.md`
- `docs/contracts/capability-plane.md`
- `docs/contracts/policy-decision.md`
- `docs/contracts/discovery-report.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

**Audience**: Core maintainers, architecture contributors, runtime/service implementers

If this document conflicts with older mixed-language service notes or shell-first assumptions, this document wins.

## 1. Problem Statement

The current repository is a local reference shell and runtime.
That is the correct current product form.

But some concerns are naturally local while others are naturally shared.
If those concerns are not separated, the shell becomes an accidental backend and future service evolution becomes a rewrite instead of an extension.

This document defines how the repository should evolve from:

- local reference shell + local runtime

to:

- shared world contracts
- service-ready boundaries
- optional world-service components

without turning the current shell into a fake distributed system too early.

## 2. What Should Stay Local

Some capabilities remain fundamentally shell-hosted or machine-local:

- live browser hosting and pane bounds
- local environment/request-context binding
- local quick-resume and offline preview orchestration
- local shell interaction state
- file picker and path-open host integration
- shell focus and view composition

These concerns should not be prematurely moved into a world service.

The correct goal is not “remote everything”.
The correct goal is “make shared concerns service-ready while preserving local ownership for local-only concerns”.

## 3. What Should Become Shared-Plane Ready

The following concerns already benefit from shared contracts and can later be backed by a world service:

- command/query/event transport
- capability discovery
- policy decision inputs/results
- audit and replay metadata
- plugin capability and surface registries
- graph asset metadata, lineage, and template promotion metadata
- collaboration discovery/session state
- discovery reporting
- world-state queries and world-action mutation contracts

These concerns may remain locally implemented today while still using the same future-ready contract shapes.

That is exactly the point of the current refactor.

## 4. Current Service-Ready Seams in the Repository

The repository already contains important service-ready seams:

### 4.1 Shared envelope transport

The command/query/event paths now use one shared envelope model instead of each handler shaping custom payloads forever.

Relevant contracts:

- `engine/contracts/envelope.h`
- `engine/contracts/action_envelope.h`
- `docs/contracts/command-query-event-envelope.md`

### 4.2 Shared capability and policy model

Capability execution no longer depends on raw manifest reads or ad hoc handler-only flags.
It now depends on normalized descriptors plus `PolicyDecision`.

Relevant contracts:

- `engine/contracts/capability_descriptor.h`
- `engine/policy/policy_subject_descriptor.h`
- `engine/policy/policy_decision.h`
- `docs/contracts/capability-plane.md`

### 4.3 Shared discovery reporting

Capability and plugin discovery no longer use unrelated top-level report objects.
They use the same `DiscoveryResult<T>` / `DiscoveryReport` contract.

Relevant contracts:

- `engine/contracts/discovery_report.h`
- `docs/contracts/discovery-report.md`

### 4.4 Extracted handler services

The CEF layer has already started separating routing from implementation by extracting query, invoke, and policy helper services.

Examples:

- `engine/app/capability_registry_query.cc`
- `engine/app/capability_registry_support.cc`
- `engine/app/plugin_registry_query.cc`
- `engine/app/plugin_registry_policy_projection.cc`
- `engine/app/policy_runtime_support.cc`
- `engine/runtime/log_event_sink.h`
- `engine/shell_api/task_runner.h`
- `shells/cef-shell/plugin_invoke_capabilities.cc`
- `engine/app/collab_invoke_capabilities.cc`
- `engine/app/sync_capability_queries.cc`
- `shells/cef-shell/async_builtin_capability_queries.cc`
- `shells/cef-shell/async_builtin_capability_invokes.cc`
- `shells/cef-shell/agent_action_invoke_capability.cc`
- `shells/cef-shell/offline_cache_manager.cc`
- `shells/cef-shell/snapshotter.cc`

These are not the world service yet.
They are the necessary decomposition step before any future service boundary can be taken seriously.

## 5. Anti-Pattern to Avoid

The main anti-pattern is turning the current shell into a fake service by hiding product truth in handler glue and then calling it “backend”.

Examples of what not to do:

- invent handler-private discovery or policy semantics
- keep raw manifest interpretation in request handlers
- reintroduce shell-owned domain truth because a local path feels convenient
- create a parallel “service payload” shape that differs from the local contract shape

The correct evolution path is:

1. normalize descriptors and runtime subjects
2. unify transport
3. unify policy and discovery contracts
4. keep machine-canonical fields structured rather than hiding them in Markdown or shell-local notes
5. extract local runtime services behind those contracts
6. only then decide which services may later be remote

## 6. Candidate Future World-Service Responsibilities

If and when a shared world service exists, it should focus on concerns that are naturally cross-shell, cross-machine, or organization-scoped.

Good candidates:

- collaboration session management
- shared audit aggregation
- organization policy distribution
- capability/plugin/template global indexing
- asset lineage and template promotion indexing
- shared world-state replication
- run coordination where the run is not inherently machine-local
- cross-organization interface handoff

Poor candidates:

- shell mouse interactions
- pane drag/resize state
- local webview hosting
- local file picker flows
- local-only environment/request-context implementations

## 7. Current Refactor Guidance

Given the current repository state, the practical service-evolution rule is:

- keep local runtime and shell concerns local
- make every shared semantic concern use contracts that could later survive transport relocation

That means current work should continue to:

- reduce `App.tsx` from orchestration mudball to composition root plus feature hooks/components
- reduce giant CEF handlers into query/invoke/policy services
- widen registry-driven validation
- keep docs aligned with the active contract set instead of preserving shell-era prose

## 8. Relationship to the Reference Shell

The reference shell is not a temporary embarrassment.
It is the proving ground for:

- high-bandwidth interaction
- envelope stability
- policy and audit integration
- capability and plugin runtime semantics
- snapshot/share/environment behavior

Service evolution should preserve these strengths, not erase them.

The right question is not “when do we replace the local app with a backend?”
The right question is “which shared concerns already have stable enough contracts to stop being shell-owned?”

## 9. Current Technical Debt

The main blockers to credible service evolution are now narrower than before:

- remaining Workbench orchestration concentration in `apps/ui/src/App.tsx`
- remaining dispatch glue in `shells/cef-shell/ipc_capability_handler.cc`
- remaining browser-shell orchestration concentrated under `shells/cef-shell/*`
- mixed-language or outdated docs that still describe earlier shell-owned behavior as if it were current truth
- the shell-on runner entrypoint still remains a large validation/orchestration surface in `shells/cef-shell/runner_main.cc`

These are concrete, bounded refactor targets.

## 10. Documentation Rule

This file defines service evolution direction.

It should not duplicate:

- envelope field semantics
- capability plane field semantics
- discovery report schema details
- plugin manifest normalization rules

Those belong in their respective source-of-truth contract documents.

This document should stay focused on one question:

what must be true in the local codebase so future shared-world service evolution does not require another semantic rewrite?
