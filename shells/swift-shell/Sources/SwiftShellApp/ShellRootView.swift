import Combine
import GraphCanvas
import KernelBridge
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
                dispatchSampleNode()
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDuplicateSelectedNode)) { _ in
                controller.performSelectedNodeDuplicate(selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellUpdateSelectedNode)) { _ in
                dispatchSelectedNodeUpdate()
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDeleteSelectedNode)) { _ in
                dispatchSelectedNodeDelete()
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellCreateSampleEdge)) { _ in
                dispatchSampleEdgeCreate()
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDuplicateSelectedEdge)) { _ in
                controller.performSelectedEdgeDuplicate(selection: selection)
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellUpdateSelectedEdge)) { _ in
                dispatchSelectedEdgeUpdate()
            }
            .onReceive(NotificationCenter.default.publisher(for: .swiftShellDeleteSelectedEdge)) { _ in
                dispatchSelectedEdgeDelete()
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
                .frame(minWidth: 520, minHeight: 420)
                .background(Color(nsColor: .windowBackgroundColor))

                InspectorSurface(
                    selectedNode: selectedNodeForInspector,
                    selectedEdge: selectedEdgeForInspector,
                    capabilityCount: controller.capabilities.count,
                    recentNodeEvents: recentNodeEventsForInspector,
                    recentEdgeEvents: recentEdgeEventsForInspector,
                    onUpdateSelectedNode: dispatchInspectorSelectedNodeUpdate,
                    onDeleteSelectedNode: dispatchInspectorSelectedNodeDelete,
                    onUpdateSelectedEdge: dispatchInspectorSelectedEdgeUpdate,
                    onDeleteSelectedEdge: dispatchInspectorSelectedEdgeDelete
                )
                .frame(minWidth: 260, idealWidth: 280, maxWidth: 320)
            }

            Divider()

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
            dispatchSampleNode()
        case .duplicateSelectedNode:
            controller.performSelectedNodeDuplicate(selection: selection)
        case .updateSelectedNode:
            dispatchSelectedNodeUpdate()
        case .deleteSelectedNode:
            dispatchSelectedNodeDelete()
        case .createSampleEdge:
            dispatchSampleEdgeCreate()
        case .duplicateSelectedEdge:
            controller.performSelectedEdgeDuplicate(selection: selection)
        case .updateSelectedEdge:
            dispatchSelectedEdgeUpdate()
        case .deleteSelectedEdge:
            dispatchSelectedEdgeDelete()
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

    private func dispatchSampleNode() {
        controller.dispatch(controller.makeSampleNodeCreateEnvelope(), selection: selection)
    }

    private func dispatchSelectedNodeUpdate() {
        guard let envelope = controller.makeSampleNodeUpdateEnvelope(selectedNodeID: selection.selectedNodeID) else {
            controller.acknowledgeNodeMutationRequiresSelection()
            return
        }
        controller.dispatch(envelope, selection: selection)
    }

    private func dispatchSelectedNodeDelete() {
        guard let envelope = controller.makeSampleNodeDeleteEnvelope(selectedNodeID: selection.selectedNodeID) else {
            controller.acknowledgeNodeMutationRequiresSelection()
            return
        }
        controller.dispatch(envelope, selection: selection)
    }

    private func dispatchSampleEdgeCreate() {
        guard let envelope = controller.makeSampleEdgeCreateEnvelope(selectedNodeID: selection.selectedNodeID) else {
            controller.acknowledgeEdgeCreationRequiresNodes()
            return
        }
        controller.dispatch(envelope, selection: selection)
    }

    private func dispatchSelectedEdgeUpdate() {
        let targetEdgeID = selection.selectedEdgeID ?? controller.selectedEdgeID
        guard let envelope = controller.makeSampleEdgeUpdateEnvelope(selectedEdgeID: targetEdgeID) else {
            controller.acknowledgeEdgeMutationRequiresEdge()
            return
        }
        controller.dispatch(envelope, selection: selection)
    }

    private func dispatchSelectedEdgeDelete() {
        let targetEdgeID = selection.selectedEdgeID ?? controller.selectedEdgeID
        guard let envelope = controller.makeSampleEdgeDeleteEnvelope(selectedEdgeID: targetEdgeID) else {
            controller.acknowledgeEdgeMutationRequiresEdge()
            return
        }
        controller.dispatch(envelope, selection: selection)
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
        controller.acknowledgeBottomPanelSelection(route)
    }

    private func clearSelectedEdgeIfNeeded(for selectedNodeID: String?) {
        guard selectedNodeID != nil, controller.selectedEdgeID != nil else {
            return
        }

        controller.selectEdge(nil)
    }
}
