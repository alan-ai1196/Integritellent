# Contract Parse and Diagnostics Semantics

## Purpose

This document is normative for contract parsing and diagnostics behavior.

## Rules

1. Internal fields use strong types.
2. Boundary payloads remain string-based.
3. Converter parsing must be fail-closed.
4. Default values are only allowed at explicit boundary layers.
5. String field parsing must classify states as: `missing`, `empty`, `invalid`, `valid`.
6. `empty` is not equivalent to `missing`.
7. Warning code, warning message, summary tag, and bucket keys must come from canonical helpers/converters.
8. Policy/runtime/projection/query code must not hardcode converged warning/tag literals.

## Required Helpers

- `ReadContractStringField(...)`
- `SetContractParseError(...)`
- `TryParse*` converter family for enum-like values
- canonical diagnostics helpers in discovery contracts:
  - `BuildDiscoveryWarning(...)`
  - `AddDiscoverySummaryTag(...)`
  - `DiscoveryWarningCodeToString(...)`
  - `DiscoverySummaryTagToString(...)`

## Parser Contract

For enum-like boundary fields:

1. If `missing`: apply boundary default when allowed, otherwise fail.
2. If `empty`: fail with `empty` state.
3. If `invalid` type/value: fail with `invalid` state.
4. If `valid`: parse with `TryParse*`; parse failure is `invalid`.

## Diagnostics Contract

1. Warning code must be a canonical warning code.
2. Warning message must be canonical for that warning code.
3. Summary tags must be canonical and unique.
4. Count fields must be non-negative integers.

## Anti-Regression

`IntegritellentRunnerCore --contract-semantics-selfcheck` is mandatory in core regression.

The selfcheck enforces:

- parser state semantics (`missing/empty/invalid/valid`)
- canonical warning/tag acceptance
- canonical bucket key behavior
- asset-manifest parse/lineage/promotion-state boundary semantics
- template-release-manifest parse/kind/promotion-state boundary semantics
- lightweight source scan for converged literal re-scatter
