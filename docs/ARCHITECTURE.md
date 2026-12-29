# Architecture

The reusable unit is a definition of work. A window can show it, a person can edit a draft and a run can bind inputs to a revision. Each has a different lifetime. A single local installation should support all three without a network service.

## What the repository builds today

The repository refresh separates build targets while preserving the merged application. [engine/app/CMakeLists.txt](../engine/app/CMakeLists.txt) owns the existing workspace, browser and application targets. The [top-level build](../CMakeLists.txt) composes them with the selected clients. The replacement specification below is a design for subsequent work.

| Existing boundary | Responsibility |
| --- | --- |
| `integri_workspace` | The [world state service](../engine/app/world_state_service.cc) and IPC response handling. Links contracts and storage independently of the agent, browser and plug-in runtimes. |
| `integri_application` | Agent, capability catalog, policy, collaboration, storage governance, settings and event handlers. Composes workspace operations, integrations and audit. |
| `integri_live_shell` | Browser lifetime and input through the [shell interfaces](../engine/shell_api). The browser implementation belongs to the shell. |
| Storage and execution | [SQLite store](../engine/store), [integrations](../engine/integrations), [descriptors](../engine/contracts), [policy](../engine/policy), [registries](../engine/runtime) and [audit](../engine/audit). |
| Clients | [Mac package](../shells/swift-shell) and [native host](../tools/swift-shell/bridge_host_main.cc), [headless runner](../tools/runner-core), [Windows CEF](../shells/cef-shell) and [browser UI](../apps/ui). The Mac client still has preview-only paths. |

## Replacement design

Keep a portable domain independent of storage, UI, model providers and session handles. Give the application layer responsibility for commands, queries and review decisions. Give adapters responsibility for atomic storage, browser sessions, network calls, model I/O and distribution. A client projects the result into one or more windows. One installation can embed these layers. Introduce a service boundary only for a demonstrated isolation, sharing or performance need.

| Owner | Durable data | Window-local or derived data |
| --- | --- | --- |
| Workspace | IDs, sources, typed relationships, committed layout, draft edits | Camera, search, selection, focus, temporary drag and return path |
| Method | Asset identity, revisions, branch heads, input definitions, steps, reviews and outputs | Editable diagrams, model summaries and template previews |
| Run | Pinned method revision, input versions, attempt history, decisions and artifact IDs | Progress presentation, comparisons and filtered views |
| Artifact store | Captures, versions, checksums, retention decisions and missing references | Thumbnails, excerpts, indexes and exports |

Do not build a compatibility layer. Remove displaced interfaces, aliases, dual writes, fallback previews and old readers at cutover. Replace callers, contracts, tests and documentation together. Keep old sources recoverable in Git and real user profiles out of experiments. Start new development with an isolated profile.

## Workspace selection and mutations

1. Reject an explicitly unknown workspace ID without opening another graph. With no explicit request use a valid saved selection, the default, then catalog order. Only an empty catalog may bootstrap a new workspace.
2. Read the catalog, graph and folder contents from one consistent snapshot. Publish the assembled value after success. Retire pane and tab mapping fields. Check membership, parentage and ownership on every mutation. Surface broken references without silently substituting current content.
3. Separate a window's focus and route from the saved graph. Restore where the user came from on Back, including after a cross-reference. Editing layout cannot rewrite run history.
4. An unavailable or mismatched host must show a recoverable error. Require an explicit outcome for every command. Neither a preview nor a successful transport exchange can stand in for a committed write.

## Reusable work

Model a method as an asset with named heads and immutable revisions. A commit supplies the expected parent. Duplicate IDs and stale parents fail without moving a branch. Each run pins a revision and binds exactly the declared inputs to nonempty source versions.

| Relationship | Permitted shape | Consequence |
| --- | --- | --- |
| Contains | Forest, at most one parent | Open or return within an object hierarchy. |
| Reference | Cross-links and cycles allowed | Follow evidence and preserve the return route. |
| Dependency | Directed acyclic graph, input to consumer | A changed input marks its reachable dependents for review. Multiple incoming dependencies are valid. |
| Handoff | Explicit boundary between participants | Requires a separate permission and acceptance step. No implicit execution. |

A run comparison requires the same asset and revision. A revision change needs an explicit definition diff. Affected steps are a review set, never an authorization to rerun tools.

**Acceptance example.** Given a rubric and a paper, bind a first run to revision A. Fork a branch and change its instructions. Reopen A and change only the rubric binding. The check, review and report require attention. A separate step archiving the original paper stays valid. Neither the previous result nor the other branch changes.

## Execution and recovery requirements

Persist the definition, expected head and operation receipt atomically. Store event identity separately from correlation and causation. Return the original outcome for identical retries and reject reuse of an operation ID for different input. Deliver committed changes by workspace and cursor. On a gap, reacquire that workspace. Deduplicate command replies and event notifications before changing the view.

For each external effect, check the actor, capability, target, scope and review condition. Persist the intent, release the transaction and perform the work outside the UI thread. Distinguish awaiting review, running, succeeded, failed, cancelled and unknown outcome. Reconcile an uncertain remote write before retrying it. Keep earlier attempts and artifacts addressable. A lost audit write must remain visible.

Verify a crash between intent and completion, concurrent edits, denied access, duplicate delivery, a missing artifact and a scoped transfer across profiles. Test cold and warm start, click to visible child, drag latency, idle CPU and memory on the same named device and graph sizes. Compare an embedded implementation and a separate worker when the process boundary changes. Use the simplest option that meets the observed requirements.

## Field references

- [Structured data](contracts/structured-data-authority.md), [asset manifests](contracts/asset-manifest.md), [template releases](contracts/template-release-manifest.md), [registry entries](contracts/template-registry-entry.md) and [exchange formats](contracts/share-and-template.md).
- [Envelopes](contracts/command-query-event-envelope.md), [operations](contracts/ipc.md), [parse diagnostics](contracts/contract-parse-diagnostics-semantics.md) and [discovery](contracts/discovery-report.md).
- [Capabilities](contracts/capability-plane.md), [decisions](contracts/policy-decision.md), [subjects](contracts/policy-subject-descriptor.md) and [plug-ins](contracts/plugin-manifest-schema.md). See also the descriptors for [capabilities](contracts/capability-descriptor-schema.md), [commands](contracts/command-descriptor-schema.md), [settings](contracts/settings-descriptor-schema.md) and [context actions](contracts/context-action-descriptor-schema.md).

These references describe wire or storage fields. Product requirements and the implementation status above govern new work.
