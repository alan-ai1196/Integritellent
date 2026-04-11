# Integritellent Swift Shell Architecture

**Status**: Draft  
**Audience**: Core maintainers, shell implementers, Apple-platform contributors, runtime/bridge contributors

---

## 1. Purpose

This document defines the intended architecture of `swift-shell`, the Apple-native shell for Integritellent.

The Swift shell exists to provide:

- a native Apple graph workflow experience
- a shell that consumes the same world-kernel and contracts as the rest of the system
- a path toward Apple-native interaction quality without redefining product truth
- a platform-specific shell that remains architecturally subordinate to shared world semantics

This document does **not** define the product core.  
It defines how one shell should be built on top of the product core.

---

## 2. Architectural role

`swift-shell` is a **shell**, not a kernel, not a product fork, and not a second runtime authority.

It sits above the following shared layers:

- world-kernel
- contracts
- policy
- audit
- runtime
- storage
- sync
- shell-api / shell bridge contracts

It is responsible for:

- rendering and interacting with workspaces
- presenting graph workflow surfaces
- hosting shell-local capabilities such as fetch and external LLM provider integrations
- translating Apple-native UI and system interactions into shared contracts
- presenting Apple-native views over shared world state

It is **not** responsible for:

- redefining domain semantics
- redefining capability semantics
- redefining policy or audit semantics
- inventing shell-local world truth
- bypassing contract-based execution

---

## 3. High-level architecture

The intended structure of Swift shell is:

### 3.1 Shell App Layer
Owns:
- app lifecycle
- window creation
- shell composition
- top-level dependency wiring
- startup mode and shell configuration

### 3.2 Shell Surface Layer
Owns:
- command palette
- inspector
- run panel
- audit panel
- template panel
- settings / governance surfaces

### 3.3 Graph Canvas Layer
Owns:
- graph rendering
- camera
- input
- hit-testing
- selection
- drag / move / connect
- local interaction orchestration

### 3.4 Fetch Runtime Layer
Owns:
- external URL fetch
- structured and unstructured fetch handling
- streaming fetch
- fetch-specific result shaping before handing results into shared contracts

### 3.5 LLM Runtime Layer
Owns:
- provider abstraction
- streaming completions
- tool-capability bridging
- external LLM session handling
- shell-local provider configuration

### 3.6 Web Content Layer
Owns:
- web previews
- embedded content views
- login or auth flows
- documentation/result display surfaces

### 3.7 Kernel Bridge Layer
Owns:
- calling into shared world/runtime contracts
- adapting shell-local inputs into shared command/query/event usage
- reading shared state for rendering
- projecting shell-local actions into kernel-facing operations

The graph canvas and shell surfaces are local to Swift shell.  
The world semantics remain shared.

---

## 4. Layer boundaries

### 4.1 Shared core below the shell
Everything below the shell should remain independent of SwiftUI, AppKit, and WebKit.

This includes:
- world state
- command/query/event contracts
- capability descriptors
- policy decisions
- audit records
- template/share/snapshot schema
- storage governance semantics

### 4.2 Shell-local above the core
Everything above the bridge can be Apple-specific.

This includes:
- SwiftUI composition
- AppKit canvas implementation
- WKWebView usage
- URLSession usage
- menu/shortcut/notification integration
- drag and drop behavior

### 4.3 Bridge as a hard boundary
The bridge must be explicit.  
The shell should not “reach into” engine internals ad hoc.

The bridge is where:
- shell inputs become formal commands
- shell state requests become formal queries
- world events become UI updates
- policy errors become shell-visible feedback

---

## 5. Recommended module structure

A recommended structure is:

```text
shells/swift-shell/
  README.md
  ARCHITECTURE.md
  Package.swift

  Sources/
    SwiftShellApp/
    ShellSurfaces/
    GraphCanvas/
    FetchRuntime/
    LLMRuntime/
    WebContent/
    KernelBridge/
    5.1 SwiftShellApp
Top-level application composition.
Expected responsibilities:
app bootstrap
scene/window configuration
dependency injection root
shell startup routing
composition of canvas and supporting surfaces
5.2 ShellSurfaces
Hosts shell-local surfaces such as:
command palette
inspector
run panel
audit panel
template browser/editor
settings/governance views
These should be thin over shared contracts, not new semantic authorities.
5.3 GraphCanvas
The core graph workflow surface.
Expected responsibilities:
workspace canvas rendering
node layout rendering
edge rendering
camera and zoom
hit-testing
interaction state
drag/connect/selection behavior
visual overlays
This is expected to be performance-sensitive and input-heavy.
5.4 FetchRuntime
Responsible for:
request construction
request execution
stream handling
result shaping
fetch-specific shell-local lifecycle concerns
It must still hand final outputs back into shared world semantics through contracts.
5.5 LLMRuntime
Responsible for:
provider abstraction
provider configuration
streaming token handling
tool call bridging
LLM session orchestration
It must not become a shell-private shadow workflow engine.
5.6 WebContent
Responsible for:
web preview surfaces
embedded auth/login surfaces
documentation/result display
It is a support subsystem, not the core interaction model.
5.7 KernelBridge
Responsible for:
bridging shell-local inputs to shared contracts
shell-local state subscriptions to shared world state
command/query/event adaptation
descriptor lookup
policy- and audit-aware execution requests
This layer should be explicit and inspectable.
6. UI technology split
6.1 SwiftUI
SwiftUI should be used for:
app shell composition
panels and inspectors
command interfaces
form-based surfaces
high-level shell layout
shell settings/governance screens
6.2 AppKit
AppKit should be used for:
graph canvas
fine-grained input handling
advanced interaction behaviors
keyboard/mouse-heavy surfaces
precise hit-testing and rendering loops
The graph workflow canvas is expected to be an AppKit-backed implementation.
6.3 WebKit
WKWebView should be used when the shell benefits from embedded web content, such as:
previews
external documents
login flows
result display
WKWebView should not become the shell’s primary graph interaction surface.
7. State model
Swift shell must not treat its UI state as product truth.
We distinguish three categories of state:
7.1 Shared world state
Owned by shared kernel/runtime layers.
Examples:
workspaces
nodes
edges
interfaces
runs
artifacts
templates
audit projections
policy results
7.2 Shell-local view state
Owned by the shell.
Examples:
current selection
open panels
local camera position
temporary drag state
hover/focus state
shell panel visibility
shell navigation state
7.3 Shell-local execution/session state
Owned by shell subsystems but not product truth.
Examples:
current provider streaming buffers
local fetch session state
preview loading state
local web content sessions
draft command palette buffers
The shell should keep these categories separate and never collapse world truth into view state.
8. Command / query / event usage
Swift shell should interact with shared logic through formal contracts.
8.1 Commands
Used for:
creating/updating/moving nodes
creating edges
instantiating templates
starting runs
invoking capabilities
shell-mediated fetch/LLM actions that produce world effects
8.2 Queries
Used for:
reading workspace state
resolving capability metadata
reading audit views
loading template summaries
obtaining discovery/reporting summaries
8.3 Events
Used for:
keeping UI synchronized with world/runtime changes
showing run state changes
showing policy denials / audit updates
updating capability/run/artifact related shell views
Swift shell should never introduce a second private state protocol that diverges from the shared contract model.
9. Graph canvas architecture
The graph canvas is the most important local subsystem.
9.1 Responsibilities
It must support:
world-space camera
node rendering
edge rendering
folder/group visualization
run state indicators
selection and multi-selection
drag and reposition
connect/disconnect
local interaction feedback
context actions
future layout helpers
9.2 Recommended internal structure
Suggested internal subcomponents:
GraphSceneController
GraphCanvasView
CameraModel
SelectionModel
NodeLayer
EdgeLayer
HitTesting
InputRouter
9.3 Important principle
The canvas owns interaction mechanics, not domain truth.
It can:
maintain local transient interaction state
render different visual forms for different node kinds
It must not:
redefine node types
invent shell-local edge semantics
silently mutate kernel truth outside command pathways
10. Fetch runtime architecture
10.1 Purpose
The fetch runtime provides shell-local execution capability for:
network retrieval
document fetch
structured fetch
streaming fetch
10.2 Responsibilities
It should:
construct requests
execute requests
stream results where appropriate
classify results
return structured outputs to the shell bridge
emit world-facing effects only through formal contracts
10.3 Boundaries
The fetch runtime may be shell-local, but:
policy and audit rules must still apply
resulting artifacts must still fit shared semantics
fetch should not silently become a private shell subsystem with world impact outside contracts
11. LLM runtime architecture
11.1 Purpose
The LLM runtime enables Swift shell to connect to external LLM providers in a contract-aware way.
11.2 Responsibilities
It should provide:
provider abstraction
request shaping
streaming response handling
structured output support
tool / capability bridging
model/provider configuration surfaces
11.3 Provider model
A provider abstraction should exist so the shell is not coupled to one vendor.
Examples:
OpenAI-compatible provider
local provider
other external providers
11.4 Important boundary
The LLM runtime does not redefine workflow execution semantics.
It may:
assist command creation
help generate or refine nodes/edges/templates
perform capability-backed actions
It must:
respect policy gates
respect audit requirements
respect capability-plane boundaries
route world-impacting operations through shared command pathways
12. Web content architecture
12.1 Purpose
The web content layer exists to host web content when useful.
12.2 Use cases
login/auth
result previews
document rendering
embedded external tools
browser-like preview panes
12.3 Boundaries
Web content is not the primary shell substrate.
It should not:
own graph state
redefine world state
bypass policy or audit through direct embedded logic
13. Bridge architecture
The kernel bridge is the most important architectural boundary in Swift shell.
13.1 Why it exists
Without a clear bridge, shell code will gradually accumulate product truth and runtime-specific shortcuts.
13.2 Responsibilities
The bridge should:
expose shared queries to the shell
expose command dispatching
expose event subscriptions
normalize shell-local interactions into shared operations
adapt shared descriptors into shell-friendly models
provide policy-aware action mediation
13.3 Non-responsibilities
The bridge should not:
invent new domain semantics
contain large amounts of shell UI code
become a second runtime
embed platform-specific interaction logic unrelated to shared contracts
14. Policy and audit responsibilities
Swift shell must treat policy and audit as first-class concerns.
14.1 Policy
The shell must:
surface policy denials clearly
request explicit approvals when required
distinguish visibility from execution permission
avoid optimistic UI behaviors that imply permissions that do not exist
14.2 Audit
The shell must:
reflect audit-relevant actions clearly
not bypass audit hooks for convenience
ensure fetch/LLM/plugin/shell-mediated actions remain traceable
present useful audit views without becoming the source of audit truth
15. Plugin and capability integration
Swift shell should support plugin- and capability-based interaction through shared registries and contracts.
15.1 It should support
command discovery
capability discovery
context action invocation
plugin-provided panes or surfaces (where appropriate)
plugin settings access
audit-aware plugin execution
15.2 It should not do
invent shell-private plugin capability semantics
directly execute plugin logic outside capability/command pathways
bypass manifest-derived policy and governance rules
16. Build and packaging stance
Swift shell should remain a shell-specific build lane, not the default development path for the entire repository.
16.1 Required architectural stance
core/headless remains the default development path
Swift shell is an opt-in Apple-native shell lane
its build system should not reintroduce hard coupling into core/kernel targets
16.2 Implementation flexibility
Swift shell may use:
Swift Package Manager
Xcode project/workspace
other Apple-native build organization
But whatever choice is made, it must preserve the shell-vs-kernel boundary.
17. Relationship to future Apple-native directions
Swift shell is also an architectural stepping stone.
It can help validate:
Apple-native graph workflows
native shell replaceability
Apple ecosystem integration patterns
future native or spatial shell evolution
However, the current Swift shell should not overreach into speculative future product forms before the graph workflow shell is solid.
18. Recommended first implementation order
Step 1
app bootstrap
package/build skeleton
bridge skeleton
minimal shell composition
Step 2
graph canvas foundation
node/edge rendering
camera
selection
movement
Step 3
command palette
inspector
run/audit/template surfaces
Step 4
fetch runtime
artifact-aware fetch integration
Step 5
LLM runtime
provider abstraction
tool/capability integration
Step 6
optional web content surfaces
richer system integrations
19. Success criteria
Swift shell architecture is on track when:
graph interaction is real and native-feeling
shell logic stays clearly separated from world truth
fetch and LLM capabilities integrate without bypassing contracts
AppKit/SwiftUI/WebKit roles are clearly separated
the shell can evolve without forcing kernel changes
the shell proves that Integritellent is not architecturally bound to CEF
20. Summary
Swift shell should be built as a true Apple-native shell over the shared Integritellent world.
Its architecture should:
keep world truth in shared layers
keep graph interaction as a first-class native capability
keep fetch and LLM runtime shell-local but contract-aware
keep policy and audit integrated
keep shell code from becoming a second kernel
The shell is where Apple-native interaction happens.
The kernel is where product truth lives.
Swift shell succeeds only if those two remain clearly separated.