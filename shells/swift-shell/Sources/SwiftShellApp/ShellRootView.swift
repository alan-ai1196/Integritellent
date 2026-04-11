import GraphCanvas
import KernelBridge
import ShellSurfaces
import SwiftUI

public struct ShellRootView: View {
    private let environment: SwiftShellEnvironment

    @State private var workspace: WorkspaceGraphSnapshot = .bootstrap
    @State private var capabilities: [CapabilityDescriptor] = []
    @State private var events: [KernelEnvelope] = []
    @State private var surfaceState = ShellSurfaceState()
    @State private var camera = GraphCameraModel()
    @State private var selection = GraphSelectionModel(selectedNodeID: WorkspaceGraphSnapshot.bootstrap.nodes.first?.id)
    @State private var bootstrapTask: Task<Void, Never>?
    @State private var hasBootstrapped = false
    @State private var statusLine = "Bridge idle."

    public init(environment: SwiftShellEnvironment) {
        self.environment = environment
    }

    public var body: some View {
        VStack(spacing: 0) {
            HSplitView {
                CommandPaletteSurface(
                    state: surfaceState,
                    capabilities: capabilities,
                    onSubmit: handleCommandPaletteSelection
                )
                .frame(minWidth: 260, idealWidth: 280, maxWidth: 320)

                GraphCanvasRootView(
                    workspace: workspace,
                    camera: camera,
                    selection: selection,
                    onCommand: dispatch
                )
                .frame(minWidth: 520, minHeight: 420)
                .background(Color(nsColor: .windowBackgroundColor))

                InspectorSurface(
                    selectedNode: selectedNode,
                    capabilityCount: capabilities.count
                )
                .frame(minWidth: 260, idealWidth: 280, maxWidth: 320)
            }

            Divider()

            ShellPanelsDeck(
                state: surfaceState,
                events: events,
                providerNames: environment.providerDisplayNames
            )
            .frame(minHeight: 220, maxHeight: 260)
        }
        .navigationTitle(workspace.workspaceTitle)
        .toolbar {
            ToolbarItem(placement: .principal) {
                VStack(alignment: .leading, spacing: 2) {
                    Text(workspace.workspaceTitle)
                        .font(.headline)
                    Text(statusLine)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
            }
        }
        .task {
            guard !hasBootstrapped else { return }
            hasBootstrapped = true
            await bootstrap()
        }
        .onReceive(NotificationCenter.default.publisher(for: .swiftShellReloadWorkspace)) { _ in
            Task {
                await reloadWorkspace()
            }
        }
        .onReceive(NotificationCenter.default.publisher(for: .swiftShellFocusCanvas)) { _ in
            statusLine = "Canvas focus command routed through the shell command layer."
        }
        .onDisappear {
            bootstrapTask?.cancel()
        }
    }

    private var selectedNode: NodeDescriptor? {
        workspace.nodes.first { $0.id == selection.selectedNodeID }
    }

    private func bootstrap() async {
        await reloadWorkspace()
        await loadCapabilities()
        await subscribeToEvents()
    }

    private func reloadWorkspace() async {
        do {
            workspace = try await environment.bridge.queryWorkspaceGraph(workspaceID: nil)
            statusLine = "Workspace loaded from kernel bridge scaffold."
        } catch {
            statusLine = "Workspace query failed: \(error.localizedDescription)"
        }
    }

    private func loadCapabilities() async {
        do {
            capabilities = try await environment.bridge.lookupCapabilities(ids: [])
        } catch {
            statusLine = "Capability lookup failed: \(error.localizedDescription)"
        }
    }

    private func subscribeToEvents() async {
        bootstrapTask?.cancel()
        let stream = await environment.bridge.subscribe(
            to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
        )

        bootstrapTask = Task {
            for await event in stream {
                await MainActor.run {
                    events.insert(event, at: 0)
                }
            }
        }
    }

    @MainActor
    private func dispatch(_ envelope: KernelEnvelope) {
        Task {
            do {
                let result = try await environment.bridge.dispatch(command: envelope)
                await MainActor.run {
                    statusLine = result.message
                    selection.selectedNodeID = envelope.target["node_id"]?.stringValue
                    if !result.emittedEvents.isEmpty {
                        events.insert(contentsOf: result.emittedEvents.reversed(), at: 0)
                    }
                }
            } catch {
                await MainActor.run {
                    statusLine = "Dispatch failed: \(error.localizedDescription)"
                }
            }
        }
    }

    private func handleCommandPaletteSelection(_ command: ShellCommandItem) {
        switch command.id {
        case "workspace.refresh":
            Task {
                await reloadWorkspace()
            }
        case "canvas.focus":
            statusLine = "Graph canvas focus requested from command palette."
        case "settings.open":
            NSApp.sendAction(Selector(("showSettingsWindow:")), to: nil, from: nil)
            statusLine = "Settings command routed to the app scene."
        default:
            statusLine = "Selected command: \(command.title)"
        }
    }
}
