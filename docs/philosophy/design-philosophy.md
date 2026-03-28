# Design Philosophy

**Status**: Active draft
**Source of Truth Inputs**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/contracts/capability-plane.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/policy-decision.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

**Audience**: Core maintainers, plugin authors, shell/runtime implementers, strategy contributors

If this document conflicts with older mixed-language philosophy notes or shell-era review language, this document wins.

## 1. Product Thesis

Integritellent is not trying to become:

- a UI-bound desktop application
- a chat-first AI wrapper
- a traditional workflow tool with a thin plugin layer

Integritellent is trying to become a structured digital work world where:

- human intent can be externalized into durable structures
- agent and plugin behavior can be executed under shared policy and audit rules
- collaboration can happen on top of explicit contracts instead of hidden shell state
- shells can evolve without redefining the product

That thesis has direct engineering consequences.
It is not branding language.

## 2. World-Model-First

The system should treat the product as a world model plus runtime contracts, not as a React tree plus a set of shell callbacks.

In practical repository terms, the product truth should live in:

- world-state and world-action contracts
- capability descriptors and policy subjects
- policy decisions and audit obligations
- storage governance and share/snapshot semantics
- normalized plugin descriptors
- shared discovery and envelope contracts

The product truth should not live in:

- `App.tsx` local orchestration state
- ad hoc handler-only JSON payload shaping
- raw plugin manifest reads in shell handlers
- per-surface reporting objects that duplicate shared contract semantics

This is why the current refactor keeps moving logic out of `apps/ui/src/App.tsx` and out of giant CEF handlers.

## 3. Method Externalization

The core value proposition is to convert implicit work into explicit, inspectable structure.

That means the system must support transitions like:

- manual browsing -> explicit pane/node state
- remembered process -> explicit template/share structure
- informal plugin action -> normalized command/context-action/capability descriptors
- local interaction -> auditable command/query/event chain

Method externalization is not only a UX principle.
It is also a contract principle:

- the system should prefer explicit domain commands over hidden reducer mutations
- the system should prefer normalized descriptors over raw manifest semantics
- the system should prefer shared discovery reports over one-off UI-only summaries

## 4. Human, Agent, and Plugin Symmetry

Humans, agents, plugins, and collaboration peers do not need identical UX.
They do need shared runtime semantics.

That is why the current contract stack distinguishes:

- `CapabilityDescriptor`
- `CommandDescriptor`
- `ContextActionDescriptor`
- `SettingsDescriptor`
- `PolicySubjectDescriptor`
- `PolicyDecision`

The point is not to flatten every actor into one generic execution path.
The point is to make different execution subjects legible to the same policy, audit, and discovery machinery.

This is also why:

- plugin commands are not fake capabilities
- context actions are not authority grants
- settings writes are not disguised capability invokes

The system stays expressive by preserving semantic distinctions, then unifying policy and transport underneath.

## 5. Semantic Domains, Unified Transport

Integritellent intentionally keeps explicit semantic prefixes:

- `workspace.*`
- `snapshot.*`
- `node.*`
- `audit.*`
- `env.*`
- `share.*`
- `runtime.*`
- `shell.*`
- `system.*`
- `diagnostics.*`

This preserves domain meaning.

At the same time, transport is unified:

- commands return command envelopes
- queries return query envelopes
- events preserve the same envelope metadata model
- migrated UI clients go through typed helper modules

This is the practical meaning of “semantic domains remain explicit while transport is unified”.

## 6. Capability Plane as Governance Plane

The capability plane is not just a plugin feature.
It is the place where runtime execution becomes governable.

Current repository direction:

- builtin capabilities normalize through the builtin metadata authority table
- plugin capabilities normalize through plugin runtime descriptor loading
- discovery routes through `DiscoveryResult<T>` / `DiscoveryReport`
- execution routes through `PolicyDecision`

This matters philosophically because Integritellent should not grow by adding more privileged side paths.
It should grow by adding more explicit surfaces that enter shared policy and audit machinery.

## 7. Local-First, Not Local-Only

The current reference shell remains local-first for good reasons:

- low-latency interaction
- local browser hosting
- local environment binding
- offline assets and quick resume
- direct shell composition

But local-first does not mean shell-owned truth.

The architecture should keep a clean split:

- local shell owns rendering and host interaction
- shared contracts own semantics
- future service evolution may centralize shared world concerns without stealing local-only concerns such as pane hosting

This is why “service-ready” does not mean “move everything into a backend”.

## 8. Replaceable Shells, Stable Contracts

The current repository is still the official CEF/React reference shell.
It is not the final architecture boundary.

Engineering implication:

- a future shell should be able to consume the same world-state, capability, envelope, and discovery contracts
- a new shell may replace rendering, focus management, or interaction metaphors
- a new shell may not redefine the domain model, policy semantics, or discovery reporting contract

This is the concrete reason documentation and code cleanup matter together.
If docs keep parallel shell-era semantics alive, code will drift back toward shell-owned truth.

## 9. Current Refactor Reading

As of the current repository state, the philosophy is no longer purely aspirational.
It is already visible in concrete refactor moves:

- plugin, collab, and agent execution paths have been re-routed through shared capability/policy flows
- discovery reporting has one shared contract
- plugin surfaces normalize into formal descriptors
- `App.tsx` has been progressively reduced by moving state, rendering, and helper logic into dedicated modules
- mixed-language architecture docs are being replaced by English source-of-truth documents tied to the current codebase

The biggest remaining shell-side concentration is Workbench orchestration.
That is now a bounded decomposition problem, not a repository-wide ambiguity.

## 10. Documentation Rule

This document defines the philosophy, not every schema.

When another document needs to explain a concrete runtime shape, it should reference the contract or architecture source of truth instead of copying philosophy language into operational docs.

Use:

- this file for product philosophy
- `docs/architecture/world-kernel-and-shell-architecture.md` for architecture split
- `docs/contracts/*.md` for concrete runtime contracts

Do not maintain parallel prose that redefines the same idea at three different abstraction levels.
