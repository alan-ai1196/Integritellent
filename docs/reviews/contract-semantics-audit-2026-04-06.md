# Contract Semantics Audit (2026-04-06)

## Scope

This audit verifies the X52/X53 contract convergence line with three goals:

1. converter and parser failure semantics are fail-closed
2. diagnostics and warning generation points are canonical
3. literal and bucket convergence has anti-regression guards

Audit scope includes:

- `engine/contracts/capability_descriptor.*`
- `engine/contracts/discovery_report.*`
- `engine/integrations/plugin_runtime.cc`
- `engine/app/capability_registry_query.cc`
- `engine/app/plugin_registry_policy_projection.cc`
- `tools/runner-core/core_main.cc`
- `scripts/selfcheck.ps1`

## Findings

### 1. Converter fallback risk (resolved)

Previous state had fallback-style converter APIs (`Parse*`) that could silently coerce invalid values to defaults.

Resolution:

- contract code paths now use strict `TryParse*` plus explicit boundary defaulting only when state is `missing`
- fallback converter declarations were removed from `capability_descriptor.h`

### 2. Missing vs empty vs invalid ambiguity (resolved)

Previous state did not consistently classify string fields.

Resolution:

- introduced unified parse semantic helper:
	- `ContractStringFieldState = missing|empty|invalid|valid`
	- `ReadContractStringField(...)`
	- `SetContractParseError(...)`
- applied to capability, discovery, and plugin parser boundaries

### 3. Discovery warning/tag canonicality gap (resolved)

Previous `ParseDiscoveryWarning` and `ParseDiscoveryReport` accepted arbitrary warning code/message and summary tag strings.

Resolution:

- added strict parsers:
	- `TryParseDiscoveryWarningCode(...)`
	- `TryParseDiscoverySummaryTag(...)`
- warning message now must match canonical default for warning code
- summary tags are validated and canonicalized through helper APIs

### 4. Literal re-scatter regression risk (resolved with guard)

Previous state relied on code review discipline.

Resolution:

- added `--contract-semantics-selfcheck` in `IntegritellentRunnerCore`
- selfcheck now performs lightweight source scan over:
	- `engine/app`
	- `engine/policy`
	- `engine/runtime`
- scan fails on:
	- direct converged warning/tag literals
	- direct `summary_tags.push_back(...)` outside helper flow
	- direct `DiscoveryWarning{...}` construction
	- non-canonical bucket key assignments for execution/side-effect/deprecation buckets

## Runtime Verification

`ctest --preset ninja-selfcheck-release` now includes `--contract-semantics-selfcheck` as part of the core regression suite.

Expected selfcheck report fields:

- `contract_semantics_selfcheck=PASS`
- `descriptor_semantics=PASS`
- `discovery_semantics=PASS`
- `canonical_bucket_keys=PASS`
- `literal_guard_scan=PASS`

## Residual Risk

- The lightweight scan is intentionally token-based and scoped to app/policy/runtime directories.
- If new diagnostics channels are introduced outside these areas, scan roots should be expanded in the same change.
