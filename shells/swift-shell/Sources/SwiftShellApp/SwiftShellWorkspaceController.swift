import GraphCanvas
import KernelBridge
import Observation
import ShellSurfaces

public enum ShellCommandRoute {
    case reloadWorkspace
    case focusCanvas
    case openSettings
    case inspectCapability(String)
}

@MainActor
@Observable
public final class SwiftShellWorkspaceController {
    public private(set) var workspace: WorkspaceGraphSnapshot
    public private(set) var capabilities: [CapabilityDescriptor]
    public private(set) var events: [KernelEnvelope]
    public private(set) var statusLine: String

    private let environment: SwiftShellEnvironment
    private var hasBootstrapped = false
    private var eventTask: Task<Void, Never>?

    public init(environment: SwiftShellEnvironment) {
        self.environment = environment
        self.workspace = .bootstrap
        self.capabilities = []
        self.events = []
        self.statusLine = "Bridge idle."
    }

    public func bootstrapIfNeeded() async {
        guard !hasBootstrapped else { return }
        hasBootstrapped = true
        await reloadWorkspace()
        await loadCapabilities()
        await subscribeToEvents()
    }

    public func reloadWorkspace() async {
        do {
            workspace = try await environment.bridge.queryWorkspaceGraph(workspaceID: nil)
            statusLine = "Workspace loaded from kernel bridge scaffold."
        } catch {
            statusLine = "Workspace query failed: \(error.localizedDescription)"
        }
    }

    public func dispatch(_ envelope: KernelEnvelope, selection: GraphSelectionModel) {
        Task {
            do {
                let result = try await environment.bridge.dispatch(command: envelope)
                await MainActor.run {
                    self.statusLine = result.message
                    selection.selectedNodeID = envelope.target["node_id"]?.stringValue
                    if !result.emittedEvents.isEmpty {
                        self.events.insert(contentsOf: result.emittedEvents.reversed(), at: 0)
                    }
                }
            } catch {
                await MainActor.run {
                    self.statusLine = "Dispatch failed: \(error.localizedDescription)"
                }
            }
        }
    }

    public func route(for command: ShellCommandItem) -> ShellCommandRoute {
        switch command.id {
        case "workspace.refresh":
            return .reloadWorkspace
        case "canvas.focus":
            return .focusCanvas
        case "settings.open":
            return .openSettings
        default:
            return .inspectCapability(command.id)
        }
    }

    public func acknowledgeFocusCanvas() {
        statusLine = "Graph canvas focus requested from the shell command layer."
    }

    public func acknowledgeCapabilitySelection(_ capabilityID: String) {
        statusLine = "Selected capability scaffold: \(capabilityID)"
    }

    public var providerNames: [String] {
        environment.providerDisplayNames
    }

    private func loadCapabilities() async {
        do {
            capabilities = try await environment.bridge.lookupCapabilities(ids: [])
        } catch {
            statusLine = "Capability lookup failed: \(error.localizedDescription)"
        }
    }

    private func subscribeToEvents() async {
        eventTask?.cancel()
        let stream = await environment.bridge.subscribe(
            to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
        )

        eventTask = Task {
            for await event in stream {
                await MainActor.run {
                    self.events.insert(event, at: 0)
                }
            }
        }
    }
}
