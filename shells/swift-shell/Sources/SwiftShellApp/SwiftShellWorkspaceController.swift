import Foundation
import GraphCanvas
import KernelBridge
import Observation
import ShellSurfaces

public enum ShellCommandRoute {
    case reloadWorkspace
    case showBottomPanel(SwiftShellBottomPanelRoute)
    case openAuxiliaryWindow(SwiftShellAuxiliaryWindowRoute)
    case refreshTemplateRegistry
    case exportCurrentWorkspaceTemplate
    case importSelectedTemplate
    case createSampleNode
    case duplicateSelectedNode
    case updateSelectedNode
    case deleteSelectedNode
    case createSampleEdge
    case duplicateSelectedEdge
    case updateSelectedEdge
    case deleteSelectedEdge
    case focusCanvas
    case openSettings
    case inspectCapability(String)
}

@MainActor
@Observable
public final class SwiftShellWorkspaceController {
    public private(set) var workspace: WorkspaceGraphSnapshot
    public private(set) var capabilities: [CapabilityDescriptor]
    public private(set) var templates: TemplateRegistryCatalog
    public private(set) var lastTemplateExport: TemplateExportOperationResult?
    public private(set) var lastTemplateImport: TemplateImportOperationResult?
    public private(set) var events: [KernelEnvelope]
    public private(set) var statusLine: String
    public private(set) var selectedEdgeID: String?

    private let environment: SwiftShellEnvironment
    private var pendingNodeMoves: [String: GraphPoint]
    private var hasBootstrapped = false
    private var eventTask: Task<Void, Never>?

    public init(environment: SwiftShellEnvironment) {
        self.environment = environment
        self.workspace = .bootstrap
        self.capabilities = []
        self.templates = .preview
        self.lastTemplateExport = nil
        self.lastTemplateImport = nil
        self.events = []
        self.statusLine = "Bridge idle."
        self.selectedEdgeID = nil
        self.pendingNodeMoves = [:]
    }

    public func bootstrapIfNeeded() async {
        guard !hasBootstrapped else { return }
        hasBootstrapped = true
        await reloadWorkspace()
        await loadCapabilities()
        await loadTemplates()
        await subscribeToEvents()
    }

    public func reloadWorkspace() async {
        do {
            let queriedWorkspace = try await environment.bridge.queryWorkspaceGraph(workspaceID: nil)
            workspace = queriedWorkspace
            reconcilePendingGraphEdits(with: queriedWorkspace)
            statusLine = "Workspace loaded from kernel bridge scaffold."
        } catch {
            statusLine = "Workspace query failed: \(error.localizedDescription)"
        }
    }

    public func dispatch(_ envelope: KernelEnvelope, selection: GraphSelectionModel) {
        let action = envelope.payload["action"]?.objectValue
        let actionType = action?["type"]?.stringValue
        let pendingMoveNodeID = pendingMoveNodeID(from: action)
        let nodeIDsBeforeDispatch = Set(workspace.nodes.map(\.id))
        let edgeIDsBeforeDispatch = Set(workspace.edges.map(\.id))

        Task {
            do {
                let result = try await environment.bridge.dispatch(command: envelope)
                await MainActor.run {
                    let presentation = result.emittedEvents.first.map(KernelEventPresentation.init(event:))
                    self.statusLine = presentation?.statusSummary ?? result.message

                    self.applyPostDispatchSelection(
                        actionType: actionType,
                        action: action,
                        presentation: presentation,
                        selection: selection
                    )

                    if !result.emittedEvents.isEmpty {
                        self.events.insert(contentsOf: result.emittedEvents.reversed(), at: 0)
                    }
                }
                if envelope.messageName == "world.action.apply" {
                    await self.reloadWorkspace()
                    await MainActor.run {
                        self.applyPostReloadSelectionFallback(
                            actionType: actionType,
                            nodeIDsBeforeDispatch: nodeIDsBeforeDispatch,
                            edgeIDsBeforeDispatch: edgeIDsBeforeDispatch,
                            selection: selection
                        )
                    }
                }
            } catch {
                await MainActor.run {
                    if let pendingMoveNodeID {
                        self.removePendingNodeMove(pendingMoveNodeID)
                    }
                    self.statusLine = "Dispatch failed: \(error.localizedDescription)"
                }
            }
        }
    }

    public func applyPostReloadSelectionFallback(
        actionType: String?,
        nodeIDsBeforeDispatch: Set<String>,
        edgeIDsBeforeDispatch: Set<String>,
        selection: GraphSelectionModel
    ) {
        switch actionType {
        case "node.create":
            if let createdNode = workspace.nodes.first(where: { !nodeIDsBeforeDispatch.contains($0.id) }) {
                selection.selectedNodeID = createdNode.id
                statusLine = "Created and selected node \(createdNode.id)."
            }
        case "edge.create":
            if let createdEdge = workspace.edges.first(where: { !edgeIDsBeforeDispatch.contains($0.id) }) {
                selection.selectedEdgeID = createdEdge.id
                selectedEdgeID = createdEdge.id
                statusLine = "Created and selected edge \(createdEdge.id)."
            }
        default:
            return
        }
    }

    public func applyPostDispatchSelection(
        actionType: String?,
        action: [String: JSONValue]?,
        presentation: KernelEventPresentation?,
        selection: GraphSelectionModel
    ) {
        switch actionType {
        case "node.create":
            if let entityID = presentation?.entityID {
                selection.selectedNodeID = entityID
            }
        case "node.update":
            if let nodeID = action?["node_id"]?.stringValue ?? presentation?.entityID {
                selection.selectedNodeID = nodeID
            }
        case "node.delete":
            let deletedNodeID = action?["node_id"]?.stringValue ?? presentation?.entityID
            if selection.selectedNodeID == deletedNodeID {
                selection.selectedNodeID = nil
            }
        case "edge.create":
            if let edgeID = presentation?.entityID {
                selection.selectedEdgeID = edgeID
                selectedEdgeID = edgeID
            }
        case "edge.update":
            if let edgeID = action?["edge_id"]?.stringValue ?? presentation?.entityID {
                selection.selectedEdgeID = edgeID
                selectedEdgeID = edgeID
            }
        case "edge.delete":
            let deletedEdgeID = action?["edge_id"]?.stringValue ?? presentation?.entityID
            if selection.selectedEdgeID == deletedEdgeID {
                selection.selectedEdgeID = nil
            }
            if selectedEdgeID == deletedEdgeID {
                selectedEdgeID = nil
            }
        default:
            break
        }
    }

    public var canvasWorkspaceProjection: WorkspaceGraphSnapshot {
        guard !pendingNodeMoves.isEmpty else {
            return workspace
        }

        var projectedWorkspace = workspace
        projectedWorkspace.nodes = workspace.nodes.map { node in
            guard let pendingPosition = pendingNodeMoves[node.id] else {
                return node
            }

            var projectedNode = node
            projectedNode.position = pendingPosition
            return projectedNode
        }
        return projectedWorkspace
    }

    public var pendingGraphEditCount: Int {
        pendingNodeMoves.count
    }

    public func recordPendingNodeMove(nodeID: String, position: GraphPoint) {
        guard workspace.nodes.contains(where: { $0.id == nodeID }) else {
            return
        }

        var moves = pendingNodeMoves
        moves[nodeID] = position
        pendingNodeMoves = moves
    }

    public func reconcilePendingGraphEdits(with workspace: WorkspaceGraphSnapshot) {
        var moves = pendingNodeMoves

        for (nodeID, pendingPosition) in moves {
            guard let node = workspace.nodes.first(where: { $0.id == nodeID }) else {
                moves.removeValue(forKey: nodeID)
                continue
            }

            if node.position == pendingPosition {
                moves.removeValue(forKey: nodeID)
            }
        }

        pendingNodeMoves = moves
    }

    public func route(for command: ShellCommandItem) -> ShellCommandRoute {
        if let bottomPanelRoute = SwiftShellBottomPanelRoute(commandID: command.id) {
            return .showBottomPanel(bottomPanelRoute)
        }

        if let auxiliaryWindowRoute = SwiftShellAuxiliaryWindowRoute(commandID: command.id) {
            return .openAuxiliaryWindow(auxiliaryWindowRoute)
        }

        switch command.id {
        case "workspace.refresh":
            return .reloadWorkspace
        case "template.refresh.registry":
            return .refreshTemplateRegistry
        case "template.export.current":
            return .exportCurrentWorkspaceTemplate
        case "template.import.selected":
            return .importSelectedTemplate
        case "node.create.sample":
            return .createSampleNode
        case "node.duplicate.selected":
            return .duplicateSelectedNode
        case "node.update.selected":
            return .updateSelectedNode
        case "node.delete.selected":
            return .deleteSelectedNode
        case "edge.create.sample":
            return .createSampleEdge
        case "edge.duplicate.selected":
            return .duplicateSelectedEdge
        case "edge.update.selected":
            return .updateSelectedEdge
        case "edge.delete.selected":
            return .deleteSelectedEdge
        case "canvas.focus":
            return .focusCanvas
        case "settings.open":
            return .openSettings
        default:
            return .inspectCapability(command.id)
        }
    }

    public func acknowledgeBottomPanelSelection(_ route: SwiftShellBottomPanelRoute) {
        statusLine = "Switched the main shell deck to the \(route.presentationTitle)."
    }

    public func acknowledgeBottomPanelUnavailable(_ route: SwiftShellBottomPanelRoute) {
        statusLine = "\(route.presentationTitle.capitalized) is not available in this shell surface build yet."
    }

    public func acknowledgeFocusCanvas() {
        statusLine = "Graph canvas focus requested from the shell command layer."
    }

    public func acknowledgeWindowOpen(_ route: SwiftShellAuxiliaryWindowRoute) {
        statusLine = "Opened \(route.presentationTitle)."
    }

    public func acknowledgeCapabilitySelection(_ capabilityID: String) {
        statusLine = "Selected capability scaffold: \(capabilityID)"
    }

    public func acknowledgeTemplateSelectionRequired() {
        statusLine = "Select a template entry before importing it."
    }

    public func acknowledgeEdgeCreationRequiresNodes() {
        statusLine = "At least two nodes are required before creating a sample edge."
    }

    public func acknowledgeEdgeMutationRequiresEdge() {
        statusLine = "Select an edge in the shell before updating or deleting it."
    }

    public func acknowledgeNodeMutationRequiresSelection() {
        statusLine = "Select a node in the shell before updating or deleting it."
    }

    public func acknowledgeInspectorNodeTitleRequired() {
        statusLine = "Enter a node title before applying inspector edits."
    }

    public func acknowledgeInspectorNodeDetailsUnchanged() {
        statusLine = "Adjust node details in the inspector before applying bridge-backed updates."
    }

    public func acknowledgeInspectorEdgeLabelRequired() {
        statusLine = "Enter an edge label before applying inspector edits."
    }

    public func acknowledgeInspectorEdgeDetailsUnchanged() {
        statusLine = "Adjust edge details in the inspector before applying bridge-backed updates."
    }

    public func selectNode(_ nodeID: String?) {
        if let nodeID {
            statusLine = "Selected node \(nodeID) locally in the shell."
        } else {
            statusLine = "Selection cleared in the shell."
        }
    }

    public func selectEdge(_ edgeID: String?) {
        selectedEdgeID = edgeID

        if let edgeID {
            statusLine = "Selected edge \(edgeID) locally in the shell."
        } else {
            statusLine = "Edge selection cleared in the shell."
        }
    }

    public func reconcileSelectedEdge(in workspace: WorkspaceGraphSnapshot) {
        guard let selectedEdgeID,
              !workspace.edges.contains(where: { $0.id == selectedEdgeID }) else {
            return
        }

        self.selectedEdgeID = nil
    }

    public func makeSampleNodeCreateEnvelope() -> KernelEnvelope {
        let offset = Double(workspace.nodes.count * 36)
        return .worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string("Swift Shell Node \(workspace.nodes.count + 1)"),
                "note": .string("Created through the Swift shell bridge host."),
                "x": .number(160 + offset),
                "y": .number(160 + offset),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeNodeCreateEnvelope(at position: GraphPoint) -> KernelEnvelope {
        .worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string("Swift Shell Node \(workspace.nodes.count + 1)"),
                "note": .string("Created from the Swift shell canvas."),
                "x": .number(position.x),
                "y": .number(position.y),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeSelectedNodeDuplicateEnvelope(selectedNodeID: String?) -> KernelEnvelope? {
        guard let selectedNodeID,
              let sourceNode = workspace.nodes.first(where: { $0.id == selectedNodeID }) else {
            return nil
        }

        var action: [String: JSONValue] = [
            "type": .string("node.create"),
            "workspace_id": .string(workspace.workspaceID),
            "node_type": .string(sourceNode.kind),
            "state": .string("open"),
            "title": .string("\(sourceNode.title) Copy"),
            "x": .number(sourceNode.position.x + 32),
            "y": .number(sourceNode.position.y + 32),
            "w": .number(sourceNode.size.x),
            "h": .number(sourceNode.size.y),
            "is_focused": .bool(false),
            "correlation_id": .string(UUID().uuidString),
        ]

        if let url = sourceNode.url {
            action["url"] = .string(url)
        }
        if let note = sourceNode.note {
            action["note"] = .string(note)
        }
        if let color = sourceNode.color {
            action["color"] = .string(color)
        }

        return .worldAction(action)
    }

    public func makeNodeUpdateEnvelope(
        selectedNodeID: String?,
        title: String,
        note: String = "Updated through the Swift shell bridge host."
    ) -> KernelEnvelope? {
        guard let selectedNodeID,
              workspace.nodes.contains(where: { $0.id == selectedNodeID }) else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("node.update"),
                "node_id": .string(selectedNodeID),
                "title": .string(title),
                "note": .string(note),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeNodeDetailUpdateEnvelope(
        selectedNodeID: String?,
        request: InspectorNodeEditRequest
    ) -> KernelEnvelope? {
        guard let selectedNodeID,
              let node = workspace.nodes.first(where: { $0.id == selectedNodeID }) else {
            return nil
        }

        var action: [String: JSONValue] = [
            "type": .string("node.update"),
            "node_id": .string(selectedNodeID),
            "correlation_id": .string(UUID().uuidString),
        ]

        if request.title != node.title {
            action["title"] = .string(request.title)
        }
        if request.kind != node.kind {
            action["node_type"] = .string(request.kind)
        }
        if request.position.x != node.position.x {
            action["x"] = .number(request.position.x)
        }
        if request.position.y != node.position.y {
            action["y"] = .number(request.position.y)
        }
        if request.size.x != node.size.x {
            action["w"] = .number(request.size.x)
        }
        if request.size.y != node.size.y {
            action["h"] = .number(request.size.y)
        }

        guard action.count > 3 else {
            return nil
        }

        return .worldAction(action)
    }

    public func makeNodeMoveEnvelope(
        nodeID: String,
        position: GraphPoint
    ) -> KernelEnvelope? {
        guard workspace.nodes.contains(where: { $0.id == nodeID }) else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("node.update"),
                "node_id": .string(nodeID),
                "x": .number(position.x),
                "y": .number(position.y),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeSampleNodeUpdateEnvelope(selectedNodeID: String?) -> KernelEnvelope? {
        guard let selectedNodeID,
              let node = workspace.nodes.first(where: { $0.id == selectedNodeID }) else {
            return nil
        }

        return makeNodeUpdateEnvelope(
            selectedNodeID: node.id,
            title: "\(node.title) Updated"
        )
    }

    public func makeSampleNodeDeleteEnvelope(selectedNodeID: String?) -> KernelEnvelope? {
        guard let selectedNodeID,
              workspace.nodes.contains(where: { $0.id == selectedNodeID }) else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("node.delete"),
                "node_id": .string(selectedNodeID),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeSampleEdgeCreateEnvelope(selectedNodeID: String?) -> KernelEnvelope? {
        guard workspace.nodes.count >= 2 else {
            return nil
        }

        let fromNodeID = selectedNodeID ?? workspace.nodes.first?.id
        guard let fromNodeID,
              let toNodeID = workspace.nodes.first(where: { $0.id != fromNodeID })?.id else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(fromNodeID),
                "to_node_id": .string(toNodeID),
                "relation_type": .string("reference"),
                "label": .string("Swift Shell Edge \(workspace.edges.count + 1)"),
                "weakened": .bool(false),
                "broken": .bool(false),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeEdgeCreateEnvelope(sourceNodeID: String, targetNodeID: String) -> KernelEnvelope? {
        guard sourceNodeID != targetNodeID,
              workspace.nodes.contains(where: { $0.id == sourceNodeID }),
              workspace.nodes.contains(where: { $0.id == targetNodeID }) else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(sourceNodeID),
                "to_node_id": .string(targetNodeID),
                "relation_type": .string("reference"),
                "label": .string("Swift Shell Edge \(workspace.edges.count + 1)"),
                "weakened": .bool(false),
                "broken": .bool(false),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeSelectedEdgeDuplicateEnvelope(selectedEdgeID: String?) -> KernelEnvelope? {
        guard let selectedEdgeID,
              let sourceEdge = workspace.edges.first(where: { $0.id == selectedEdgeID }),
              workspace.nodes.contains(where: { $0.id == sourceEdge.fromNodeID }),
              workspace.nodes.contains(where: { $0.id == sourceEdge.toNodeID }) else {
            return nil
        }

        var action: [String: JSONValue] = [
            "type": .string("edge.create"),
            "workspace_id": .string(workspace.workspaceID),
            "from_node_id": .string(sourceEdge.fromNodeID),
            "to_node_id": .string(sourceEdge.toNodeID),
            "relation_type": .string(sourceEdge.kind),
            "label": .string("\(sourceEdge.label) Copy"),
            "weakened": .bool(sourceEdge.weakened),
            "broken": .bool(sourceEdge.broken),
            "correlation_id": .string(UUID().uuidString),
        ]

        if let sourceURL = sourceEdge.sourceURL {
            action["source_url"] = .string(sourceURL)
        }
        if let sourceAnchorText = sourceEdge.sourceAnchorText {
            action["source_anchor_text"] = .string(sourceAnchorText)
        }

        return .worldAction(action)
    }

    public func makeEdgeUpdateEnvelope(selectedEdgeID: String?, label: String) -> KernelEnvelope? {
        makeEdgeDetailUpdateEnvelope(
            selectedEdgeID: selectedEdgeID,
            request: InspectorEdgeEditRequest(label: label)
        )
    }

    public func makeEdgeDetailUpdateEnvelope(
        selectedEdgeID: String?,
        request: InspectorEdgeEditRequest
    ) -> KernelEnvelope? {
        guard let selectedEdgeID,
              let edge = workspace.edges.first(where: { $0.id == selectedEdgeID }) else {
            return nil
        }

        var action: [String: JSONValue] = [
            "type": .string("edge.update"),
            "edge_id": .string(selectedEdgeID),
            "correlation_id": .string(UUID().uuidString),
        ]

        if request.label != edge.label {
            action["label"] = .string(request.label)
        }
        if let sourceURL = request.sourceURL {
            action["source_url"] = sourceURL.isEmpty ? .null : .string(sourceURL)
        }
        if let sourceAnchorText = request.sourceAnchorText {
            action["source_anchor_text"] = sourceAnchorText.isEmpty ? .null : .string(sourceAnchorText)
        }
        if let weakened = request.weakened {
            action["weakened"] = .bool(weakened)
        }
        if let broken = request.broken {
            action["broken"] = .bool(broken)
        }

        guard action.count > 3 else {
            return nil
        }

        return .worldAction(action)
    }

    public func makeSampleEdgeUpdateEnvelope(selectedEdgeID: String?) -> KernelEnvelope? {
        guard let selectedEdgeID,
              let edge = workspace.edges.first(where: { $0.id == selectedEdgeID }) else {
            return nil
        }

        return makeEdgeUpdateEnvelope(
            selectedEdgeID: edge.id,
            label: "\(edge.label) Updated"
        )
    }

    public func makeSampleEdgeDeleteEnvelope(selectedEdgeID: String?) -> KernelEnvelope? {
        guard let selectedEdgeID,
              workspace.edges.contains(where: { $0.id == selectedEdgeID }) else {
            return nil
        }

        return .worldAction(
            [
                "type": .string("edge.delete"),
                "edge_id": .string(selectedEdgeID),
                "correlation_id": .string(UUID().uuidString),
            ]
        )
    }

    public func makeGraphCommandEnvelope(
        for route: ShellCommandRoute,
        selection: GraphSelectionModel
    ) -> KernelEnvelope? {
        switch route {
        case .createSampleNode:
            return makeSampleNodeCreateEnvelope()
        case .duplicateSelectedNode:
            return makeSelectedNodeDuplicateEnvelope(selectedNodeID: selection.selectedNodeID)
        case .updateSelectedNode:
            return makeSampleNodeUpdateEnvelope(selectedNodeID: selection.selectedNodeID)
        case .deleteSelectedNode:
            return makeSampleNodeDeleteEnvelope(selectedNodeID: selection.selectedNodeID)
        case .createSampleEdge:
            return makeSampleEdgeCreateEnvelope(selectedNodeID: selection.selectedNodeID)
        case .duplicateSelectedEdge:
            return makeSelectedEdgeDuplicateEnvelope(selectedEdgeID: selection.selectedEdgeID ?? selectedEdgeID)
        case .updateSelectedEdge:
            return makeSampleEdgeUpdateEnvelope(selectedEdgeID: selection.selectedEdgeID ?? selectedEdgeID)
        case .deleteSelectedEdge:
            return makeSampleEdgeDeleteEnvelope(selectedEdgeID: selection.selectedEdgeID ?? selectedEdgeID)
        default:
            return nil
        }
    }

    public func performGraphCommand(_ route: ShellCommandRoute, selection: GraphSelectionModel) {
        guard let envelope = makeGraphCommandEnvelope(for: route, selection: selection) else {
            acknowledgeMissingGraphCommandInput(for: route)
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func acknowledgeMissingGraphCommandInput(for route: ShellCommandRoute) {
        switch route {
        case .createSampleEdge:
            acknowledgeEdgeCreationRequiresNodes()
        case .duplicateSelectedEdge, .updateSelectedEdge, .deleteSelectedEdge:
            acknowledgeEdgeMutationRequiresEdge()
        case .duplicateSelectedNode, .updateSelectedNode, .deleteSelectedNode:
            acknowledgeNodeMutationRequiresSelection()
        default:
            statusLine = "Graph command is not available from this route."
        }
    }

    public func performInspectorSelectedNodeUpdate(title: String, selection: GraphSelectionModel) {
        let trimmedTitle = title.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedTitle.isEmpty else {
            acknowledgeInspectorNodeTitleRequired()
            return
        }

        guard let envelope = makeNodeUpdateEnvelope(
            selectedNodeID: selection.selectedNodeID,
            title: trimmedTitle,
            note: "Updated through the Swift shell inspector."
        ) else {
            acknowledgeNodeMutationRequiresSelection()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performInspectorSelectedNodeUpdate(request: InspectorNodeEditRequest, selection: GraphSelectionModel) {
        guard selection.selectedNodeID != nil else {
            acknowledgeNodeMutationRequiresSelection()
            return
        }

        guard let envelope = makeNodeDetailUpdateEnvelope(
            selectedNodeID: selection.selectedNodeID,
            request: request
        ) else {
            acknowledgeInspectorNodeDetailsUnchanged()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performNodeMove(nodeID: String, position: GraphPoint, selection: GraphSelectionModel) {
        guard let envelope = makeNodeMoveEnvelope(nodeID: nodeID, position: position) else {
            acknowledgeNodeMutationRequiresSelection()
            return
        }

        recordPendingNodeMove(nodeID: nodeID, position: position)
        statusLine = "Moving node \(nodeID) through the bridge host."
        dispatch(envelope, selection: selection)
    }

    public func performCanvasNodeCreate(at position: GraphPoint, selection: GraphSelectionModel) {
        dispatch(makeNodeCreateEnvelope(at: position), selection: selection)
    }

    public func performInspectorSelectedNodeDelete(selection: GraphSelectionModel) {
        guard let envelope = makeSampleNodeDeleteEnvelope(selectedNodeID: selection.selectedNodeID) else {
            acknowledgeNodeMutationRequiresSelection()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performInspectorSelectedEdgeUpdate(label: String, selection: GraphSelectionModel) {
        let trimmedLabel = label.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedLabel.isEmpty else {
            acknowledgeInspectorEdgeLabelRequired()
            return
        }

        let targetEdgeID = selection.selectedEdgeID ?? selectedEdgeID
        guard let envelope = makeEdgeUpdateEnvelope(
            selectedEdgeID: targetEdgeID,
            label: trimmedLabel
        ) else {
            acknowledgeEdgeMutationRequiresEdge()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performInspectorSelectedEdgeUpdate(request: InspectorEdgeEditRequest, selection: GraphSelectionModel) {
        let targetEdgeID = selection.selectedEdgeID ?? selectedEdgeID
        guard targetEdgeID != nil else {
            acknowledgeEdgeMutationRequiresEdge()
            return
        }

        guard let envelope = makeEdgeDetailUpdateEnvelope(
            selectedEdgeID: targetEdgeID,
            request: request
        ) else {
            acknowledgeInspectorEdgeDetailsUnchanged()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performInspectorSelectedEdgeDelete(selection: GraphSelectionModel) {
        let targetEdgeID = selection.selectedEdgeID ?? selectedEdgeID
        guard let envelope = makeSampleEdgeDeleteEnvelope(selectedEdgeID: targetEdgeID) else {
            acknowledgeEdgeMutationRequiresEdge()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performCanvasEdgeCreate(sourceNodeID: String, targetNodeID: String, selection: GraphSelectionModel) {
        guard let envelope = makeEdgeCreateEnvelope(sourceNodeID: sourceNodeID, targetNodeID: targetNodeID) else {
            acknowledgeEdgeCreationRequiresNodes()
            return
        }

        dispatch(envelope, selection: selection)
    }

    public func performCanvasDeleteSelection(_ target: GraphHitTarget, selection: GraphSelectionModel) {
        switch target {
        case .canvas:
            acknowledgeNodeMutationRequiresSelection()
        case .node(let nodeID):
            guard let envelope = makeSampleNodeDeleteEnvelope(selectedNodeID: nodeID) else {
                acknowledgeNodeMutationRequiresSelection()
                return
            }
            dispatch(envelope, selection: selection)
        case .edge(let edgeID):
            guard let envelope = makeSampleEdgeDeleteEnvelope(selectedEdgeID: edgeID) else {
                acknowledgeEdgeMutationRequiresEdge()
                return
            }
            dispatch(envelope, selection: selection)
        }
    }

    public var providerNames: [String] {
        environment.providerDisplayNames
    }

    public var bridgeDiagnostics: BridgeDiagnosticsDescriptor? {
        environment.bridgeDiagnostics
    }

    private func pendingMoveNodeID(from action: [String: JSONValue]?) -> String? {
        guard action?["type"]?.stringValue == "node.update",
              action?["x"]?.numberValue != nil,
              action?["y"]?.numberValue != nil else {
            return nil
        }

        return action?["node_id"]?.stringValue
    }

    private func removePendingNodeMove(_ nodeID: String) {
        var moves = pendingNodeMoves
        moves.removeValue(forKey: nodeID)
        pendingNodeMoves = moves
    }

    public func exportCurrentWorkspaceTemplate() async -> TemplateExportOperationResult? {
        do {
            let exportResult = try await environment.bridge.exportTemplate(
                TemplateExportRequest(
                    workspaceID: workspace.workspaceID,
                    name: workspace.workspaceTitle,
                    description: "Exported from Swift Shell",
                    sourceWorkspaceRef: workspace.workspaceID,
                    templatePromotionState: "candidate",
                    targetUserTemplateLibrary: true
                )
            )
            lastTemplateExport = exportResult
            statusLine = "Template exported to \(exportResult.zipPath)."
            await loadTemplates()
            return exportResult
        } catch {
            statusLine = "Template export failed: \(error.localizedDescription)"
            return nil
        }
    }

    public func refreshTemplateRegistry() async {
        await loadTemplates()
        statusLine = "Template registry refreshed."
    }

    public func importTemplate(_ entry: TemplateRegistryEntry, preset: TemplateImportPreset) async {
        do {
            let importResult = try await environment.bridge.importTemplate(
                TemplateImportRequest(
                    zipPath: entry.zipPath,
                    selectedContentTypes: preset.selectedContentTypes
                )
            )
            lastTemplateImport = importResult
            statusLine = "Template imported with preset \(preset.title) into workspace \(importResult.workspaceID)."
            workspace = try await environment.bridge.queryWorkspaceGraph(workspaceID: importResult.workspaceID)
            await loadTemplates()
        } catch {
            statusLine = "Template import failed: \(error.localizedDescription)"
        }
    }

    private func loadTemplates() async {
        do {
            templates = try await environment.bridge.queryTemplateRegistry(nil)
        } catch {
            statusLine = "Template registry query failed: \(error.localizedDescription)"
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
        eventTask?.cancel()
        let stream = await environment.bridge.subscribe(
            to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
        )

        eventTask = Task {
            for await event in stream {
                await MainActor.run {
                    self.events.insert(event, at: 0)
                    let presentation = KernelEventPresentation(event: event)
                    if presentation.shouldAcknowledgeInStatusLine {
                        self.statusLine = "Observed \(presentation.statusSummary)"
                    }
                }
            }
        }
    }
}
