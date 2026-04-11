# Workflow Graph Domain Model

**Status**: Active draft
**Source of Truth Inputs**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/contracts/capability-plane.md`
- `docs/contracts/policy-decision.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

**Audience**: Core maintainers, runtime implementers, plugin authors, shell designers, agent/runtime engineers

If this document conflicts with older mixed-language graph notes or shell-era tab/pane language, this document wins.

## 1. Purpose

This document defines the domain model that the current reference shell is supposed to project, not replace.

It exists to keep the repository aligned around one kernel-facing model for:

- world-state representation
- executable work structure
- capability attachment
- policy and audit integration
- run and artifact tracking
- template/share/snapshot evolution

This document is not a UI layout guide.
It is the semantic model the UI should consume.

## 2. Core Domain Objects

The current workflow graph centers on these domain objects:

- `World`
- `Workspace`
- `GraphAsset`
- `Node`
- `Interface`
- `Edge`
- `Capability`
- `Policy`
- `Run`
- `Artifact`
- `AuditRecord`
- `Template`

These objects form one connected model.
They are not separate product subsystems glued together by shell code.

## 3. World and Workspace

### 3.1 World

`World` is the top-level semantic container.

It owns:

- shared policy roots
- shared capability registry context
- shared audit and discovery semantics
- cross-workspace relationships
- future service-ready shared-state boundaries

The current local application may host one world implicitly, but the contracts should remain valid even when multiple worlds or remotely backed worlds exist.

### 3.2 Workspace

`Workspace` is a scoped working area inside the world.

It owns:

- a subset of nodes and edges
- workspace-local preferences and projection hints
- workspace-scoped snapshot/share/import-export behavior
- workspace-scoped run and artifact views

The important rule is:

- shell tabs and panes are not the workspace truth
- nodes and edges are the workspace truth

The current repository already reflects this by removing runtime-facing legacy `TabRow` / `PaneRow` truth and by projecting Workbench shell data from desktop nodes.

## 3.3 GraphAsset

`GraphAsset` is the long-lived reusable identity for graph work.

It is distinct from a workspace:

- workspace is the current working context
- graph asset is the reusable evolving thing

A graph asset may carry or reference:

- structure refs
- lineage and ancestry
- branch/revision identity
- capability/policy refs
- run/audit refs
- narrative refs
- template promotion state

This is the missing semantic layer between “current workspace” and “published template”.

## 4. Node

`Node` is the primary unit of structure in the graph.

A node may represent:

- a pane-backed work unit
- a folder or grouping projection
- a method block
- a run-related view node
- a system or code content unit
- a future organization, actor, or capability attachment point

The key architectural rule is that node semantics belong to the kernel-facing model, while tab/pane naming is shell projection.

Current code implication:

- node mutation should route through `node.*` commands or world actions
- shell projection should derive tabs/panes from node state instead of creating a separate runtime truth model

## 5. Interface

`Interface` is the explicit boundary object that makes a node or service edgeable and governable.

Interfaces exist so the model can distinguish:

- “this object exists”
- “this object exposes a callable/consumable boundary”

That distinction matters for:

- capability binding
- collaboration handoff
- policy enforcement
- external integration
- future organization or service boundaries

The current repository does not yet expose every interface object as a first-class surface in the shell, but the domain model should preserve it as a distinct concept.

## 6. Edge

`Edge` is not generic decoration.
It represents typed relationship semantics.

Examples include:

- reference or navigation links
- workflow dependencies
- collaboration or handoff relations
- capability or interface attachment
- provenance or audit-relevant links

Edges therefore carry more meaning than “line between boxes”.

This is why edge behavior should continue to route through explicit world/domain contracts instead of shell-only layout plumbing.

## 7. Capability

`Capability` represents executable capability bodies, not every UI trigger or every plugin surface.

Current contract alignment:

- capabilities use `CapabilityDescriptor`
- commands, context actions, and settings use their own descriptors
- all of them may project into `PolicySubjectDescriptor`
- execution uses `PolicyDecision`

This means the graph model can attach capabilities to nodes or interfaces without flattening every executable surface into the same semantic kind.

## 8. Policy

`Policy` is part of the domain model, not an external afterthought.

It governs:

- who can see
- who can invoke
- who can mutate
- what audit level is required
- what storage classes are allowed
- what context restrictions apply

The graph model must therefore remain compatible with:

- actor-aware policy checks
- capability subject checks
- command/context-action/settings subject checks
- future organization and collaboration scopes

This is why policy-related behavior cannot remain buried in shell-only code paths.

## 9. Run, Artifact, and AuditRecord

### 9.1 Run

`Run` represents execution lifecycle, not just a UI row in a history table.

A run may carry:

- lifecycle state
- origin
- timestamps
- event stream
- rebuild chain
- artifact references

### 9.2 Artifact

`Artifact` represents execution output, cached output, generated payloads, snapshots, share bundles, offline assets, or future structured outputs.

Artifact semantics must stay compatible with storage governance and audit, not just local file generation.

### 9.3 AuditRecord

`AuditRecord` represents the auditable trace attached to execution and policy-sensitive behavior.

It must remain linkable to:

- actor
- source
- target
- correlation
- causation
- policy decision references

This is why the graph model and the envelope model are coupled at the contract level.

## 10. Assets, Templates, Shares, and Snapshots

These are not side features.
They are domain-level persistence and transfer structures for the graph world.

- `GraphAsset` captures long-lived reusable graph identity and lineage
- `Template` captures a promoted/published reusable form of an asset revision
- `Share` packages transferable structure or state
- `Snapshot` captures restorable state slices with governance and lifecycle semantics

Current repository implication:

- these surfaces should keep using explicit domain names
- they should travel through shared command/query envelopes
- they should not reintroduce shell-era hidden state ownership

## 11. Shell Projection Rule

The current reference shell may render:

- workbench tabs
- workbench panes
- folders
- command docks
- internal pane routes
- live browser surfaces

But these are projections, not kernel truth.

The shell is allowed to own:

- drag state
- temporary edit state
- camera and zoom state
- menu visibility

The shell is not allowed to redefine:

- node truth
- edge truth
- capability semantics
- policy semantics
- run/audit/artifact semantics

## 12. Current Repository Reading

As of the current branch:

- runtime-facing legacy tab/pane truth has been removed
- Workbench data is projected from desktop nodes
- `App.tsx` is being decomposed so that graph/workbench rendering becomes shell composition over domain/runtime contracts
- workspace page editing already routes through `node.create`, `node.move`, `node.delete`, `node.setContent`, and `node.setMeta`

That means the repository is already moving closer to this model.
The remaining work is mostly structural decomposition and continued enforcement, not inventing the model from scratch.

## 13. Migration Guidance

When a new feature is introduced, ask:

1. Is this a new node/interface/edge/capability/policy/run/artifact/audit concept?
2. Or is it only a shell projection or interaction concern?

If it is domain truth, define it at the model/contract level first.
If it is shell projection, keep it reconstructible from the domain model.

Do not create new long-lived tab/pane-only truth paths.

## 14. Documentation Policy

This file is the source of truth for the workflow graph domain model.

It should not duplicate:

- envelope transport details
- capability-plane execution details
- plugin manifest normalization details

Those belong in the dedicated contract documents.

This file defines the semantic object model that those other contracts operate over.
