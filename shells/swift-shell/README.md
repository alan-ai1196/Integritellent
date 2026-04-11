# Integritellent Swift Shell

**Status**: Draft / Placeholder moving toward active implementation  
**Audience**: Core maintainers, shell/runtime implementers, Apple-platform contributors

---

## 1. What this is

`swift-shell` is the Apple-native shell for Integritellent.

It is **not** a separate product, and it is **not** a replacement for the world kernel.  
It is a shell that consumes the same:

- world model
- contracts
- policy and audit semantics
- capability plane
- runtime and storage semantics

as the other shells.

Its purpose is to provide a **high-quality native Apple experience** for Integritellent’s graph workflow system, while preserving the architecture rule that the **kernel remains UI-agnostic**.

---

## 2. Why this shell exists

The current CEF shell is the cross-platform reference shell. It is valuable because it gives the project a unified desktop path and a rich browser host environment.

`swift-shell` exists for a different reason:

- to provide a native Apple interaction model
- to give graph workflows a higher-bandwidth, more precise desktop feel on macOS
- to integrate naturally with Apple platform capabilities
- to validate that shells are truly replaceable and that the product is not bound to CEF
- to create a credible path toward future Apple-native surfaces, including possible spatial or MR-oriented experiences

In short:

> CEF shell proves cross-platform viability.  
> Swift shell proves that the world model is shell-independent and can support a first-class native experience.

---

## 3. Product role

The Swift shell should be understood as:

**Integritellent’s Apple-native graph workflow shell**

That means it is primarily responsible for:

- rendering and interacting with workspaces, nodes, edges, folders, and runs
- exposing command, inspection, template, run, and audit surfaces
- hosting Apple-native fetch and external LLM integrations
- presenting web content and external content previews when appropriate
- acting as a native entry point into the same world kernel used by other shells

It should **not** redefine:

- node semantics
- edge semantics
- capability semantics
- policy semantics
- audit semantics
- share/snapshot semantics
- template semantics

Those belong to the kernel and contracts layers.

---

## 4. Core principles

### 4.1 Kernel-first
The world kernel remains the source of truth.  
Swift shell renders and interacts with the world; it does not redefine it.

### 4.2 Native-first, not web-wrapped
Swift shell should not just re-host an existing web UI inside a native wrapper.  
It should provide a real Apple-native interaction model.

### 4.3 Graph workflow first
The primary job of the shell is not browsing web content.  
Its primary job is delivering a rich **graph workflow experience**.

### 4.4 Shells are replaceable
Swift shell is a shell, not a fork of the product.  
It should remain aligned with shared contracts and shared world semantics.

### 4.5 Local interaction matters
Swift shell should take advantage of Apple-native responsiveness, input precision, file system integration, and UI affordances.

### 4.6 Fetch and LLM are shell capabilities, not product truth
Fetch and external LLM integration are important shell/runtime capabilities, but they must still flow through world contracts, capability invocation, policy, and audit.

---

## 5. What Swift shell should do

Swift shell is expected to deliver six major capability areas.

### 5.1 Graph workflow surface
This is the core of the shell.

It should provide:

- workspace canvas
- node rendering
- edge rendering
- selection
- drag/move
- pan/zoom
- folder/group behavior
- context actions
- command-driven editing
- visual feedback for run state, policy state, and audit-relevant state

### 5.2 Shell surfaces
Swift shell should provide native surfaces for:

- command palette
- inspector
- run panel
- audit panel
- template panel
- settings and governance surfaces

### 5.3 Fetch capability
Swift shell should include a native fetch runtime for:

- URL fetch
- text/json/html retrieval
- streaming fetch
- fetch-backed artifacts
- policy/audit-aware fetch operations

### 5.4 External LLM capability
Swift shell should support external LLM providers through a provider abstraction, including:

- OpenAI-compatible endpoints
- local endpoints
- streaming responses
- tool-call oriented integration
- capability-plane integration

### 5.5 Web content surface
Swift shell may host web content when useful, such as:

- previews
- login flows
- documentation views
- external result panels

This is a support surface, not the core shell identity.

### 5.6 Apple-native system integration
Swift shell should take advantage of native platform features such as:

- file pickers
- save panels
- path reveal/open
- window behaviors
- keyboard shortcuts
- menus
- drag and drop
- notifications

---

## 6. What Swift shell should not do

Swift shell should not become a second kernel.

It should **not**:

- define a second world model
- define a second capability system
- introduce shell-specific product semantics
- bypass command/query/event contracts
- bypass policy checks
- bypass audit hooks
- bypass storage governance
- become a pure web wrapper
- attempt full parity with every historical CEF behavior before the core graph workflow is solid

---

## 7. Architecture stance

Swift shell should be built on top of:

- `engine/world-kernel`
- `engine/contracts`
- `engine/policy`
- `engine/audit`
- `engine/runtime`
- `engine/storage`
- `engine/sync`
- `engine/shell-api` or equivalent shell abstraction layer

It should interact with those layers through stable contracts and shell-facing bridge interfaces.

### Recommended UI structure
The intended direction is:

- **SwiftUI** for application shell composition and higher-level surfaces
- **AppKit** for the high-bandwidth graph canvas
- **native networking** for fetch and LLM runtime
- **bridge layer** for kernel integration
- **optional web content host** for previews and web surfaces

This lets the shell provide a strong native feel without redefining the product core.

---

## 8. Relationship to other shells

### CEF shell
- cross-platform reference shell
- strong browser-host integration
- current primary desktop shell

### Swift shell
- Apple-native reference shell
- graph workflow focused
- native system integration focused
- validates shell replaceability

### Future shells
This shell should also help prove the product can later support:

- web shell
- Unity or spatial shell
- lightweight observer/reviewer shells

without changing kernel semantics.

---

## 9. Scope for the first implementation

The first meaningful implementation of Swift shell should prioritize:

### Phase 1
- shell skeleton
- application bootstrap
- kernel bridge skeleton
- graph canvas scaffold
- command palette scaffold
- inspector scaffold

### Phase 2
- real node/edge workspace rendering
- node selection and movement
- pan/zoom
- basic context actions
- world-state read path
- command dispatch path

### Phase 3
- run panel
- audit panel
- template panel
- settings panel

### Phase 4
- fetch runtime
- streaming fetch
- artifact integration

### Phase 5
- external LLM providers
- streaming completions
- capability/tool integration

The shell does **not** need immediate full parity with the CEF shell before becoming valuable.

---

## 10. Repository role

The `shells/swift-shell/` directory is expected to become the home for:

- shell bootstrap
- graph canvas implementation
- shell surfaces
- fetch runtime
- LLM runtime
- kernel bridge
- Apple-native integration glue
- shell-specific docs

This directory should remain a shell implementation area, not a location for product truth.

---

## 11. Success criteria

Swift shell is successful when:

1. it can render and interact with the same world semantics as other shells
2. it provides a high-quality Apple-native graph workflow experience
3. it supports fetch and external LLM capabilities without bypassing kernel contracts
4. it remains replaceable and does not pull kernel truth into shell code
5. it proves that Integritellent is not bound to CEF as its only serious desktop path

---

## 12. Current state

At the moment, `swift-shell` is a planned shell with architecture intent and placeholder status.

That is acceptable.

The current goal is not to pretend it already exists in full, but to make sure its:

- role
- boundaries
- responsibilities
- integration path

are clearly defined before implementation accelerates.

---

## 13. Summary

Swift shell is the native Apple shell for Integritellent.

Its job is to provide:

- a first-class graph workflow experience
- native Apple interaction quality
- fetch and external LLM integration
- strong shell-level productivity surfaces

while remaining firmly grounded in the shared world kernel and contracts.

> Swift shell is not a fork of the product.  
> It is a native Apple entrance into the same world.