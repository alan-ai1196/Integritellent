# Structured Data Authority

**Status**: Active draft  
**Source of Truth Inputs**:
- `docs/contracts/command-query-event-envelope.md`
- `docs/contracts/capability-plane.md`
- `docs/contracts/asset-manifest.md`
- `docs/contracts/template-release-manifest.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

**Audience**: Core maintainers, shell authors, runtime implementers, plugin authors, LLM/runtime contributors

If this document conflicts with older docs that imply Markdown or ad hoc prose can act as runtime authority for standardized fields, this document wins.

## 1. Rule

Standardized runtime fields must not use Markdown as the source of truth.

Markdown is allowed for narrative and context.
It is not allowed to be the authoritative carrier for machine-standardized fields that the runtime must validate, diff, query, merge, or audit.

## 2. The three layers

### 2.1 Machine-canonical layer

This layer is the runtime source of truth for standardized fields.

Use it for:

- IDs
- lineage refs
- branch refs
- revision/version refs
- capability refs
- policy refs
- template promotion state
- visibility and governance classes
- lifecycle state
- structured metadata
- settings and scope fields

Required properties:

- machine-readable
- schema-friendly
- queryable
- diffable
- mergeable
- auditable

Examples in the current repo:

- envelope contracts
- capability descriptors
- plugin manifests
- discovery reports
- structured settings descriptors
- future asset manifests

### 2.2 Structured exchange layer

This layer is for import/export, APIs, debug surfaces, and LLM structured consumption.

Use it for:

- manifest JSON
- descriptor JSON
- report JSON
- structured export payloads
- transfer containers

This layer may project from canonical storage, but it must remain formally structured.
It must not quietly fall back to scraping Markdown for standardized fields.

### 2.3 Human / LLM narrative layer

This layer is for explanation and intent.

Use it for:

- purpose
- rationale
- known weaknesses
- user feedback
- design notes
- branch intent
- evolution notes
- “what this is for”
- “what is still missing”

Markdown is allowed here.
But this layer is not the authority for standardized runtime semantics.

## 3. Allowed and forbidden patterns

### 3.1 Allowed

- machine fields in canonical structs/descriptors/manifests
- Markdown narrative referenced from those structs
- explicit import flows that parse narrative text into structured fields only through validation
- examples and descriptions stored as annotation fields beside schemas

### 3.2 Forbidden

- runtime standardized fields inferred from free-form Markdown without validation
- branch or lifecycle state encoded only in prose
- policy or capability refs hidden only inside README text
- template promotion state inferred from naming conventions in narrative files

## 4. Reference vs narrative documentation

Reference docs should describe structured fields clearly and authoritatively.
Narrative docs should explain why those fields matter.

This follows the documentation separation described by Diátaxis:

- reference is authoritative and structure-mirroring
- explanation is narrative and contextual

That means:

- contract docs own field definitions
- architecture docs own conceptual relationships
- Markdown notes explain intent but do not redefine machine semantics

## 5. JSON Schema / structured contract implications

Relevant best-practice direction:

- keep validation keywords explicit
- keep annotation keywords distinct from validation semantics
- identify schema dialect/version clearly
- allow extensions in controlled structured ways
- mark lifecycle/deprecation explicitly in structured fields

In concrete repo terms:

- use explicit structured fields for lifecycle state and promotion state
- use annotation fields such as `description` only as annotation
- never treat descriptions as executable authority

## 6. Swift-shell implication

Swift-shell should be able to render:

- canonical machine metadata
- structured exchange payloads
- narrative notes

as distinct layers.

It must not need to parse Markdown to know:

- whether something is published
- what branch it belongs to
- which capability refs it carries
- which governance class it uses

## 7. Current repository rule

When introducing new asset/template metadata:

1. put standardized fields in canonical structured contracts first
2. project those fields into exchange manifests second
3. attach Markdown narrative only as explicit narrative content or references

Do not reverse that order.
