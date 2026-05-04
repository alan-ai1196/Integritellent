# Graph Asset Lifecycle

**Status**: Active draft  
**Source of Truth Inputs**:
- `docs/architecture/workflow-graph-domain-model.md`
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/structured-data-authority.md`
- `docs/contracts/asset-manifest.md`

**Audience**: Core maintainers, shell authors, runtime implementers, plugin authors

If this document conflicts with older template/share wording or ambiguous “template == graph” language, this document wins.

## 1. Purpose

This document defines the lifecycle relationship between:

- `Workspace`
- `GraphAsset`
- `Template`
- `Run`
- `Snapshot`
- `Share`
- `Artifact`

The goal is to make reusable graph work first-class without interrupting the current world-kernel-first and swift-shell workstreams.

This is a contract and architecture clarification step.
It is not a request for a full asset service, merge engine, or branching UI.

## 2. Core distinction

The current repository already has several useful concepts, but they are not yet clearly separated.

The intended model is:

- `Workspace`
  - current working context
  - editing surface and projection scope
  - may host draft graph state
- `GraphAsset`
  - long-lived reusable graph asset
  - branchable, revisable, versionable
  - may accumulate lineage, notes, runs, and governance over time
- `Template`
  - promoted reusable release form of a `GraphAsset` revision
  - not every workspace is a template
  - not every asset revision is a template
- `Run`
  - execution instance against a particular asset/template/workspace state
- `Snapshot`
  - restorable state slice
  - useful for recovery, freeze points, and replay
  - not the same thing as an asset revision
- `Share`
  - transfer/export container for moving state between environments or users
  - not automatically the canonical asset model
- `Artifact`
  - output or packaged payload produced by runs, snapshots, shares, or exports

## 3. Workspace vs GraphAsset

### 3.1 Workspace

`Workspace` remains the active working area inside the world.

It is where:

- users edit
- shells render
- graph interactions occur
- draft state may be explored quickly

`Workspace` is not automatically the reusable asset itself.

### 3.2 GraphAsset

`GraphAsset` is the reusable long-lived identity for graph work.

It exists so the system can distinguish:

- the current editing context
- the reusable structured thing being evolved through time

A `GraphAsset` may include or reference:

- graph structure
- canonical metadata
- lineage and ancestry
- branch and revision identity
- policy/capability references
- run history references
- audit/governance references
- narrative notes references
- template promotion state

This is why an asset is richer than a saved workspace or a layout snapshot.

## 4. GraphAsset internal lifecycle

The lifecycle has three different axes that must not be conflated.

### 4.1 Asset identity

The long-lived reusable object.

Examples:

- “Research method graph”
- “Customer support triage graph”
- “Native shell bootstrap method graph”

### 4.2 Branch and revision lineage

An asset may evolve through:

- branches
- revisions
- ancestry
- derivation

The important distinction is:

- branch identity expresses an evolving line of work
- revision identity expresses a concrete version of that line

### 4.3 Lifecycle state

The system should distinguish states such as:

- `draft`
- `stable`
- `published`
- `deprecated`

These are not all the same thing as branch names or version strings.

## 5. Template is narrower than asset

`Template` must stop acting as a vague synonym for “some graph-shaped thing”.

The correct definition is:

- a `Template` is a promoted reusable release form of a `GraphAsset` revision

That means:

- a workspace can exist without any template promotion
- a graph asset can exist as a draft asset without being a template
- a template should point back to an asset revision or equivalent source reference

Current repository implication:

- the current template zip format is a release/distribution projection
- it is not itself the full canonical long-lived asset model

## 6. Snapshot is not asset revision

Snapshots remain useful and important, but they must not be confused with asset lineage.

`Snapshot` is for:

- restore
- recovery
- freeze points
- replay-support
- audit-adjacent state preservation

`GraphAsset` revision is for:

- reusable identity
- branchable evolution
- version/reference stability
- promotion into template or release forms

## 7. Share is transfer, not truth

`.integrishare` and template zip containers remain useful, but they are transfer formats.

They may carry:

- graph structure
- metadata
- notes
- offline payloads
- environment or snapshot references

But the transfer container itself is not automatically the product truth.

The product truth still belongs in:

- world/kernel contracts
- canonical machine-readable metadata
- explicit lineage/policy/audit references

## 8. Narrative and machine layers

Assets need both:

- machine-canonical structured fields
- human/LLM narrative fields

The rule is:

- canonical structured fields belong in machine-readable contracts
- narrative notes belong in explicit human-facing layers

See `docs/contracts/structured-data-authority.md`.

## 9. Swift-shell relevance

This model supports the current swift-shell direction instead of interrupting it.

It allows future shells to show:

- graph structure
- machine metadata
- promotion state
- lineage
- notes and summaries

without requiring graph surfaces to parse Markdown for canonical fields.

That reduces future shell ambiguity rather than increasing it.

## 10. Current repository transition rule

The current repo should evolve by:

1. clarifying contracts and source-of-truth docs first
2. adding small canonical manifest/descriptor scaffolds second
3. only then extending storage/runtime surfaces where justified

Do not jump from today’s template/share formats straight into a full asset VCS subsystem.
