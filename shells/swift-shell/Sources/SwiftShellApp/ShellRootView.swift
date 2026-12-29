import Combine
import GraphCanvas
import KernelBridge
import Observation
import ShellSurfaces
import SwiftUI

public struct ShellRootView: View {
    @Environment(\.openWindow) private var openWindow
    @State private var controller: SwiftShellWorkspaceController
    @State private var surfaceState = ShellSurfaceState()
    @State private var camera = GraphCameraModel()
    @State private var selection = GraphSelectionModel(selectedNodeID: WorkspaceGraphSnapshot.bootstrap.nodes.first?.id)
    @State private var inputState = GraphCanvasInputState()

    public init(environment: SwiftShellEnvironment) {
        _controller = State(initialValue: SwiftShellWorkspaceController(environment: environment))
    }

    public var body: some View {
        shellCommandView
    }

    private var shellLifecycleView: some View {
        shellChromeView
            .task {
                await controller.bootstrapIfNeeded()
            }
            .onChange(of: selection.selectedNodeID) { _, newNodeID in
                clearSelectedEdgeIfNeeded(for: newNodeID)
            }
            .onChange(of: selection.selectedEdgeID) { _, newEdgeID in
                controller.selectEdge(newEdgeID)
            }
            .onChange(of: controller.workspace) { _, workspace in
                if let selectedEdgeID = selection.selectedEdgeID,
                   !workspace.edges.contains(where: { $0.id == selectedEdgeID }) {
                    selection.selectedEdgeID = nil
                }
                controller.reconcileSelectedEdge(in: workspace)
            }
    }

    private var shellCommandView: some View {
        shellTemplateCommandView
    }

    private var shellTemplateCommandView: some View {
        shellGraphCommandView
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellRefreshTemplates)) { _ in
                Task {
                    await controller.refreshTemplateRegistry()
                }
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellExportTemplate)) { _ in
                Task {
                    await controller.exportCurrentWorkspaceTemplate()
                }
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellImportSelectedTemplate)) { _ in
                importSelectedTemplate()
            }
    }

    private var shellGraphCommandView: some View {
        shellWindowCommandView
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellCreateSampleNode)) { _ in
                controller.performGraphCommand(.createSampleNode, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDuplicateSelectedNode)) { _ in
                controller.performGraphCommand(.duplicateSelectedNode, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellUpdateSelectedNode)) { _ in
                controller.performGraphCommand(.updateSelectedNode, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDeleteSelectedNode)) { _ in
                controller.performGraphCommand(.deleteSelectedNode, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellCreateSampleEdge)) { _ in
                controller.performGraphCommand(.createSampleEdge, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDuplicateSelectedEdge)) { _ in
                controller.performGraphCommand(.duplicateSelectedEdge, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellUpdateSelectedEdge)) { _ in
                controller.performGraphCommand(.updateSelectedEdge, selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDeleteSelectedEdge)) { _ in
                controller.performGraphCommand(.deleteSelectedEdge, selection: selection)
            }
    }

    private var shellWindowCommandView: some View {
        shellLifecycleView
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellReloadWorkspace)) { _ in
                Task {
                    await controller.reloadWorkspace()
                }
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellFocusCanvas)) { _ in
                controller.acknowledgeFocusCanvas()
            }
            .onReceive(bottomPanelRouteNotifications) { route in
                showBottomPanel(route)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellOpenOverviewWindow)) { _ in
                openAuxiliaryWindow(.overview)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellOpenActivityWindow)) { _ in
                openAuxiliaryWindow(.activity)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellOpenDiagnosticsWindow)) { _ in
                openAuxiliaryWindow(.diagnostics)
            }
    }

    private var bottomPanelRouteNotifications: AnyPublisher<SwiftShellBottomPanelRoute, Never> {
        Publishers.MergeMany(
            SwiftShellBottomPanelRoute.allCases.map { route in
                NotificationCenter.default.publisher(for: route.notificationName)
                    .map { _ in route }
                    .eraseToAnyPublisher()
            }
        )
        .eraseToAnyPublisher()
    }

    private var shellChromeView: some View {
        shellLayout
            .navigationTitle(controller.workspace.workspaceTitle)
            .toolbar {
                headerToolbar
            }
    }

    private var shellLayout: some View {
        VStack(spacing: 0) {
            HSplitView {
                CommandPaletteSurface(
                    state: surfaceState,
                    capabilities: controller.capabilities,
                    onSubmit: handleCommandPaletteSelection
                )
                .frame(minWidth: 260, idealWidth: 280, maxWidth: 320)

                GraphCanvasRootView(
                    workspace: controller.canvasWorkspaceProjection,
                    camera: camera,
                    selection: selection,
                    inputState: inputState,
                    onSelectionChanged: handleSelectionChanged,
                    onNodeMoveCommitted: handleNodeMoveCommitted,
                    onNodeCreateRequested: handleCanvasNodeCreateRequested,
                    onEdgeCreateRequested: handleCanvasEdgeCreateRequested,
                    onDeleteSelectionRequested: handleCanvasDeleteSelectionRequested
                )
                .overlay {
                    if controller.workspace.nodes.isEmpty {
                        EmptyCanvasActionOverlay(
                            statusLine: controller.statusLine,
                            onCreateNode: createSampleNode,
                            onOpenTemplates: openTemplatesPanel
                        )
                    }
                }
                .frame(minWidth: 560, minHeight: 500)
                .background(Color(nsColor: .windowBackgroundColor))

                InspectorSurface(
                    selectedNode: selectedNodeForInspector,
                    selectedEdge: selectedEdgeForInspector,
                    capabilityCount: controller.capabilities.count,
                    recentNodeEvents: recentNodeEventsForInspector,
                    recentEdgeEvents: recentEdgeEventsForInspector,
                    onCreateNode: createSampleNode,
                    onOpenTemplates: openTemplatesPanel,
                    onUpdateSelectedNode: dispatchInspectorSelectedNodeUpdate,
                    onDeleteSelectedNode: dispatchInspectorSelectedNodeDelete,
                    onUpdateSelectedEdge: dispatchInspectorSelectedEdgeUpdate,
                    onDeleteSelectedEdge: dispatchInspectorSelectedEdgeDelete
                )
                .frame(minWidth: 260, idealWidth: 280, maxWidth: 320)
            }

            Divider()

            if surfaceState.isBottomPanelVisible {
                ShellPanelsDeck(
                    state: surfaceState,
                    workspace: controller.workspace,
                    capabilityCount: controller.capabilities.count,
                    events: controller.events,
                    providerNames: controller.providerNames,
                    bridgeDiagnostics: controller.bridgeDiagnostics,
                    templates: controller.templates,
                    lastTemplateExport: controller.lastTemplateExport,
                    lastTemplateImport: controller.lastTemplateImport,
                    onRefreshTemplates: {
                        Task {
                            await controller.refreshTemplateRegistry()
                        }
                    },
                    onExportCurrentWorkspace: {
                        Task {
                            if let result = await controller.exportCurrentWorkspaceTemplate(),
                               let exportedTemplate = controller.templates.allEntries.first(where: { $0.zipPath == result.zipPath }) {
                                await MainActor.run {
                                    surfaceState.activeBottomPanel = .templates
                                    surfaceState.isBottomPanelVisible = true
                                    surfaceState.selectedTemplateID = exportedTemplate.id
                                }
                            }
                        }
                    },
                    onImportTemplate: { entry in
                        Task {
                            await controller.importTemplate(entry, preset: surfaceState.templateImportPreset)
                        }
                    }
                )
                .frame(minHeight: 220, maxHeight: 260)
            } else {
                CollapsedBottomPanelBar(
                    state: surfaceState,
                    statusLine: controller.statusLine,
                    eventCount: controller.events.count
                )
                .frame(height: 46)
            }
        }
    }

    @ToolbarContentBuilder
    private var headerToolbar: some ToolbarContent {
        ToolbarItem(placement: .principal) {
            ShellHeaderSummaryView(
                state: surfaceState,
                workspaceTitle: controller.workspace.workspaceTitle,
                statusLine: controller.statusLine,
                events: controller.events
            )
        }
    }

    private var selectedNodeForInspector: NodeDescriptor? {
        guard selectedEdgeForInspector == nil else {
            return nil
        }

        return controller.workspace.nodes.first { $0.id == selection.selectedNodeID }
    }

    private var selectedEdgeForInspector: EdgeDescriptor? {
        guard let selectedEdgeID = inspectorSelectedEdgeID else {
            return nil
        }

        return controller.workspace.edges.first { $0.id == selectedEdgeID }
    }

    private var inspectorSelectedEdgeID: String? {
        if let selectedEdgeID = selection.selectedEdgeID {
            return selectedEdgeID
        }

        guard selection.selectedNodeID == nil else {
            return nil
        }

        return controller.selectedEdgeID
    }

    private var recentNodeEventsForInspector: [KernelEventPresentation] {
        guard let selectedNode = selectedNodeForInspector else {
            return []
        }

        return KernelEventPresentation.recentAcknowledgedEvents(
            from: controller.events,
            matchingEntityType: "node",
            entityID: selectedNode.id,
            limit: 3
        )
    }

    private var recentEdgeEventsForInspector: [KernelEventPresentation] {
        guard let selectedEdge = selectedEdgeForInspector else {
            return []
        }

        return KernelEventPresentation.recentAcknowledgedEvents(
            from: controller.events,
            matchingEntityType: "edge",
            entityID: selectedEdge.id,
            limit: 3
        )
    }

    private func handleCommandPaletteSelection(_ command: ShellCommandItem) {
        switch controller.route(for: command) {
        case .reloadWorkspace:
            Task {
                await controller.reloadWorkspace()
            }
        case .showBottomPanel(let route):
            showBottomPanel(route)
        case .openAuxiliaryWindow(let route):
            openAuxiliaryWindow(route)
        case .refreshTemplateRegistry:
            Task {
                await controller.refreshTemplateRegistry()
            }
        case .exportCurrentWorkspaceTemplate:
            Task {
                await controller.exportCurrentWorkspaceTemplate()
            }
        case .importSelectedTemplate:
            importSelectedTemplate()
        case .createSampleNode:
            controller.performGraphCommand(.createSampleNode, selection: selection)
        case .duplicateSelectedNode:
            controller.performGraphCommand(.duplicateSelectedNode, selection: selection)
        case .updateSelectedNode:
            controller.performGraphCommand(.updateSelectedNode, selection: selection)
        case .deleteSelectedNode:
            controller.performGraphCommand(.deleteSelectedNode, selection: selection)
        case .createSampleEdge:
            controller.performGraphCommand(.createSampleEdge, selection: selection)
        case .duplicateSelectedEdge:
            controller.performGraphCommand(.duplicateSelectedEdge, selection: selection)
        case .updateSelectedEdge:
            controller.performGraphCommand(.updateSelectedEdge, selection: selection)
        case .deleteSelectedEdge:
            controller.performGraphCommand(.deleteSelectedEdge, selection: selection)
        case .focusCanvas:
            controller.acknowledgeFocusCanvas()
        case .openSettings:
            NSApp.sendAction(Selector(("showSettingsWindow:")), to: nil, from: nil)
        case .inspectCapability(let capabilityID):
            controller.acknowledgeCapabilitySelection(capabilityID)
        }
    }

    @MainActor
    private func handleSelectionChanged(_ nodeID: String?) {
        controller.selectNode(nodeID)
    }

    @MainActor
    private func handleNodeMoveCommitted(_ nodeID: String, position: GraphPoint) {
        controller.performNodeMove(nodeID: nodeID, position: position, selection: selection)
    }

    @MainActor
    private func handleCanvasNodeCreateRequested(_ position: GraphPoint) {
        controller.performCanvasNodeCreate(at: position, selection: selection)
    }

    @MainActor
    private func handleCanvasEdgeCreateRequested(_ sourceNodeID: String, _ targetNodeID: String) {
        controller.performCanvasEdgeCreate(sourceNodeID: sourceNodeID, targetNodeID: targetNodeID, selection: selection)
    }

    @MainActor
    private func handleCanvasDeleteSelectionRequested(_ target: GraphHitTarget) {
        controller.performCanvasDeleteSelection(target, selection: selection)
    }

    private func importSelectedTemplate() {
        guard let selectedTemplate = controller.templates.allEntries.first(where: { $0.id == surfaceState.selectedTemplateID }) else {
            controller.acknowledgeTemplateSelectionRequired()
            return
        }
        Task {
            await controller.importTemplate(selectedTemplate, preset: surfaceState.templateImportPreset)
        }
    }

    private func openAuxiliaryWindow(_ route: SwiftShellAuxiliaryWindowRoute) {
        openWindow(id: route.sceneID)
        controller.acknowledgeWindowOpen(route)
    }

    private func dispatchInspectorSelectedNodeUpdate(_ request: InspectorNodeEditRequest) {
        controller.performInspectorSelectedNodeUpdate(request: request, selection: selection)
    }

    private func dispatchInspectorSelectedNodeDelete() {
        controller.performInspectorSelectedNodeDelete(selection: selection)
    }

    private func dispatchInspectorSelectedEdgeUpdate(_ request: InspectorEdgeEditRequest) {
        controller.performInspectorSelectedEdgeUpdate(request: request, selection: selection)
    }

    private func dispatchInspectorSelectedEdgeDelete() {
        controller.performInspectorSelectedEdgeDelete(selection: selection)
    }

    private func showBottomPanel(_ route: SwiftShellBottomPanelRoute) {
        guard let panel = ShellBottomPanel(rawValue: route.panelRawValue) else {
            controller.acknowledgeBottomPanelUnavailable(route)
            return
        }

        surfaceState.activeBottomPanel = panel
        surfaceState.isBottomPanelVisible = true
        controller.acknowledgeBottomPanelSelection(route)
    }

    private func createSampleNode() {
        controller.performGraphCommand(.createSampleNode, selection: selection)
    }

    private func openTemplatesPanel() {
        surfaceState.activeBottomPanel = .templates
        surfaceState.isBottomPanelVisible = true
        controller.acknowledgeBottomPanelSelection(.templates)
    }

    private func clearSelectedEdgeIfNeeded(for selectedNodeID: String?) {
        guard selectedNodeID != nil, controller.selectedEdgeID != nil else {
            return
        }

        controller.selectEdge(nil)
    }
}

private struct EmptyCanvasActionOverlay: View {
    var statusLine: String
    var onCreateNode: () -> Void
    var onOpenTemplates: () -> Void

    var body: some View {
        VStack(spacing: 18) {
            Image(systemName: "rectangle.3.group.bubble.left")
                .font(.system(size: 46, weight: .light))
                .foregroundStyle(.secondary)

            VStack(spacing: 6) {
                Text("Start the Workspace")
                    .font(.title2)
                    .fontWeight(.semibold)
                Text("Create a node, double-click anywhere on the canvas, or import a template. The graph is empty until one of those actions succeeds.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
                    .frame(maxWidth: 420)
            }

            HStack(spacing: 10) {
                Button {
                    onCreateNode()
                } label: {
                    Label("Create First Node", systemImage: "plus.square")
                }
                .buttonStyle(.borderedProminent)

                Button {
                    onOpenTemplates()
                } label: {
                    Label("Import Template", systemImage: "square.stack.3d.up")
                }
            }
            .controlSize(.large)

            Text(statusLine)
                .font(.caption)
                .foregroundStyle(.tertiary)
                .lineLimit(2)
                .multilineTextAlignment(.center)
                .frame(maxWidth: 480)
        }
        .padding(28)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 22, style: .continuous))
        .overlay {
            RoundedRectangle(cornerRadius: 22, style: .continuous)
                .strokeBorder(.separator.opacity(0.45))
        }
        .padding(32)
    }
}

private struct CollapsedBottomPanelBar: View {
    @Bindable private var state: ShellSurfaceState
    var statusLine: String
    var eventCount: Int

    init(state: ShellSurfaceState, statusLine: String, eventCount: Int) {
        self.state = state
        self.statusLine = statusLine
        self.eventCount = eventCount
    }

    var body: some View {
        HStack(spacing: 12) {
            Label(statusLine, systemImage: "bolt.horizontal.circle")
                .font(.caption)
                .foregroundStyle(.secondary)
                .lineLimit(1)

            Spacer(minLength: 12)

            Text("\(eventCount) events")
                .font(.caption)
                .foregroundStyle(.tertiary)

            ForEach(ShellBottomPanel.allCases) { panel in
                Button {
                    state.activeBottomPanel = panel
                    state.isBottomPanelVisible = true
                } label: {
                    Label(panel.title, systemImage: panel.systemImage)
                }
                .buttonStyle(.borderless)
            }
        }
        .padding(.horizontal, 14)
        .background(.bar)
    }
}
