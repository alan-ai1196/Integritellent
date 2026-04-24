import Foundation
import GraphCanvas
import KernelBridge
import ShellSurfaces
import SwiftShellApp
import Testing

@Test
func bridgeDiagnosticsDescriptorUsesHostReportedSupportWhenAvailable() throws {
    let boundary = KernelBridgeBoundaryDescriptor(
        transportKind: "subprocess-flat-transport",
        contractVersion: "swift-shell-bridge-host-1",
        notes: "Uses a bridge host for shared surfaces and preview for unsupported paths."
    )
    let hostURL = try makeBridgeSupportHostScript(
        responsePayload: [
            "ok": true,
            "operation": "describe-bridge-support",
            "payload": [
                "transport_kind": "host-reported-transport",
                "contract_version": "host-report-v2",
                "notes": "Host-derived bridge support report.",
                "operations": [
                    [
                        "id": "query-world-state",
                        "title": "Query workspace graph",
                        "category": "query",
                        "support": "bridge-backed",
                        "detail": "Host-reported query support.",
                    ],
                    [
                        "id": "world.action.apply",
                        "title": "Apply supported world action",
                        "category": "world-action",
                        "support": "bridge-backed-subset",
                        "detail": "Host-reported world action subset.",
                    ],
                ],
                "world_action_support": [
                    "mode": "shared-world-action-subset",
                    "supported_types": [
                        "node.create",
                        "edge.update",
                    ],
                    "unsupported_behavior": "Unlisted actions stay unsupported or explicit preview fallback.",
                ],
                "fallback_boundaries": [
                    [
                        "id": "unsupported-world-action",
                        "scope": "world.action.apply",
                        "support": "not-advertised",
                        "detail": "Only the listed world.action types are advertised as host-backed.",
                    ],
                ],
            ],
        ]
    )

    let diagnostics = BridgeDiagnosticsDescriptor.subprocessHost(
        hostURL: hostURL,
        boundaryDescriptor: boundary
    )

    #expect(diagnostics.coverageSource == .hostReported)
    #expect(diagnostics.boundaryDescriptor.transportKind == "host-reported-transport")
    #expect(diagnostics.boundaryDescriptor.contractVersion == "host-report-v2")
    #expect(diagnostics.coverageSummary.contains("describe-bridge-support"))
    #expect(diagnostics.supportedOperations.contains(where: { $0.id == "query-world-state" && $0.support == .bridgeBacked }))
    #expect(diagnostics.supportedOperations.contains(where: { $0.id == "world.action.node.create" && $0.support == .bridgeBacked }))
    #expect(diagnostics.supportedOperations.contains(where: { $0.id == "world.action.edge.update" && $0.support == .bridgeBacked }))
    #expect(diagnostics.supportedOperations.contains(where: { $0.id == "boundary.unsupported-world-action" && $0.support == .previewFallback }))
}

@Test
func shellDiagnosticsSummaryProjectsHostReportedBridgeDiagnosticsAndObservedPreviewFallbacks() throws {
    let boundary = KernelBridgeBoundaryDescriptor(
        transportKind: "subprocess-flat-transport",
        contractVersion: "swift-shell-bridge-host-1",
        notes: "Uses a bridge host for shared surfaces and preview for unsupported paths."
    )
    let hostURL = try makeBridgeSupportHostScript(
        responsePayload: [
            "ok": true,
            "operation": "describe-bridge-support",
            "payload": [
                "transport_kind": "subprocess-flat-transport",
                "contract_version": "swift-shell-bridge-host-1",
                "notes": "Uses a bridge host for shared surfaces and preview for unsupported paths.",
                "operations": [
                    [
                        "id": "query-world-state",
                        "title": "Query workspace graph",
                        "category": "query",
                        "support": "bridge-backed",
                        "detail": "Uses the shared world-state service against the workspace store.",
                    ],
                    [
                        "id": "shell.preview.fallback",
                        "title": "Shell preview fallback boundary",
                        "category": "boundary",
                        "support": "shell-owned",
                        "detail": "Preview fallback stays shell-owned and non-authoritative.",
                    ],
                ],
                "world_action_support": [
                    "mode": "shared-world-action-subset",
                    "supported_types": [
                        "node.update",
                        "edge.delete",
                    ],
                    "unsupported_behavior": "Unlisted world.action types remain unsupported or preview fallback.",
                ],
                "fallback_boundaries": [
                    [
                        "id": "non-world-command-dispatch",
                        "scope": "command dispatch",
                        "support": "shell-preview-fallback",
                        "detail": "Unsupported command dispatch remains a shell preview fallback boundary.",
                    ],
                ],
            ],
        ]
    )
    let diagnostics = BridgeDiagnosticsDescriptor.subprocessHost(
        hostURL: hostURL,
        boundaryDescriptor: boundary
    )

    let summary = ShellDiagnosticsSummary(
        fetchRuntimeSummary: "URLSession data/bytes transport.",
        providerNames: ["OpenAI-Compatible", "Local LLM"],
        bridgeRuntimeConfiguration: ProcessTransportConfiguration(appDataDirectory: "/tmp/diagnostics/appdata"),
        capabilityCount: 2,
        templates: TemplateRegistryCatalog(builtIn: [], user: []),
        events: [
            KernelEnvelope(
                kind: .event,
                messageName: "shell.bridge.command.accepted",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-preview"),
                actor: KernelEnvelopeActor(actorType: "user", actorID: "preview"),
                payload: [:],
                meta: ["preview_transport": .bool(true)]
            ),
        ],
        bridgeDiagnostics: diagnostics
    )

    #expect(summary.bridgeTransportModeTitle == "Subprocess bridge host")
    #expect(summary.bridgeHostPath == hostURL.path)
    #expect(summary.bridgeBoundaryTransportKind == "subprocess-flat-transport")
    #expect(summary.bridgeContractVersion == "swift-shell-bridge-host-1")
    #expect(summary.bridgeBackedOperationCount > 0)
    #expect(summary.previewFallbackOperationCount > 0)
    #expect(summary.bridgeCoverageSummary.contains("describe-bridge-support"))
    #expect(summary.previewFallbackStatus.contains("observed 1 time"))
}

@Test
@MainActor
func inspectorEnvelopeBuildersUseExplicitDetailValues() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let node = WorkspaceGraphSnapshot.bootstrap.nodes.first!
    let edge = WorkspaceGraphSnapshot.bootstrap.edges.first!

    let nodeEnvelope = controller.makeNodeUpdateEnvelope(
        selectedNodeID: node.id,
        title: "Renamed Node",
        note: "Inspector note"
    )
    let edgeEnvelope = controller.makeEdgeUpdateEnvelope(
        selectedEdgeID: edge.id,
        label: "Updated Edge Label"
    )

    #expect(nodeEnvelope?.payload["action"]?.objectValue?["type"]?.stringValue == "node.update")
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["node_id"]?.stringValue == node.id)
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["title"]?.stringValue == "Renamed Node")
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["note"]?.stringValue == "Inspector note")

    #expect(edgeEnvelope?.payload["action"]?.objectValue?["type"]?.stringValue == "edge.update")
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["edge_id"]?.stringValue == edge.id)
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["label"]?.stringValue == "Updated Edge Label")
}

@Test
@MainActor
func inspectorDetailEnvelopeBuildersUseExpandedSharedFields() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let node = WorkspaceGraphSnapshot.bootstrap.nodes.first!
    let edge = WorkspaceGraphSnapshot.bootstrap.edges.first!

    let nodeEnvelope = controller.makeNodeDetailUpdateEnvelope(
        selectedNodeID: node.id,
        request: InspectorNodeEditRequest(
            title: "Expanded Node",
            kind: "workspace.graph.detail",
            position: GraphPoint(x: 200, y: 240),
            size: GraphPoint(x: 260, y: 140)
        )
    )
    let edgeEnvelope = controller.makeEdgeDetailUpdateEnvelope(
        selectedEdgeID: edge.id,
        request: InspectorEdgeEditRequest(
            label: "Expanded Edge",
            sourceURL: "https://example.com/source",
            sourceAnchorText: "Section 4.2",
            weakened: true,
            broken: true
        )
    )

    #expect(nodeEnvelope?.payload["action"]?.objectValue?["node_type"]?.stringValue == "workspace.graph.detail")
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["x"]?.numberValue == 200)
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["y"]?.numberValue == 240)
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["w"]?.numberValue == 260)
    #expect(nodeEnvelope?.payload["action"]?.objectValue?["h"]?.numberValue == 140)

    #expect(edgeEnvelope?.payload["action"]?.objectValue?["label"]?.stringValue == "Expanded Edge")
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["source_url"]?.stringValue == "https://example.com/source")
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["source_anchor_text"]?.stringValue == "Section 4.2")
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["weakened"]?.boolValue == true)
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["broken"]?.boolValue == true)
}

@Test
func inspectorEdgeEditDraftBuildsSourceAnchorTextRequest() {
    let request = InspectorEdgeEditRequest.fromDraft(
        label: " Cited Edge ",
        sourceURL: " https://example.com/source ",
        sourceAnchorText: " Section 4.2 ",
        weakened: false,
        broken: false
    )
    let clearingRequest = InspectorEdgeEditRequest.fromDraft(
        label: "Cited Edge",
        sourceURL: "",
        sourceAnchorText: "   ",
        weakened: false,
        broken: false
    )

    #expect(request?.label == "Cited Edge")
    #expect(request?.sourceURL == "https://example.com/source")
    #expect(request?.sourceAnchorText == "Section 4.2")
    #expect(clearingRequest?.sourceURL == nil)
    #expect(clearingRequest?.sourceAnchorText == nil)
}

@Test
@MainActor
func nodeMoveEnvelopeUsesExplicitGraphPosition() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let node = WorkspaceGraphSnapshot.bootstrap.nodes.first!

    let envelope = controller.makeNodeMoveEnvelope(
        nodeID: node.id,
        position: GraphPoint(x: 512, y: 384)
    )

    #expect(envelope?.payload["action"]?.objectValue?["type"]?.stringValue == "node.update")
    #expect(envelope?.payload["action"]?.objectValue?["node_id"]?.stringValue == node.id)
    #expect(envelope?.payload["action"]?.objectValue?["x"]?.numberValue == 512)
    #expect(envelope?.payload["action"]?.objectValue?["y"]?.numberValue == 384)
}

@Test
@MainActor
func canvasWorkspaceProjectionUsesPendingNodeMoveWithoutMutatingCanonicalWorkspace() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let node = WorkspaceGraphSnapshot.bootstrap.nodes.first!
    let pendingPosition = GraphPoint(x: node.position.x + 72, y: node.position.y + 48)

    controller.recordPendingNodeMove(nodeID: node.id, position: pendingPosition)

    let canonicalNode = controller.workspace.nodes.first { $0.id == node.id }
    let projectedNode = controller.canvasWorkspaceProjection.nodes.first { $0.id == node.id }

    #expect(canonicalNode?.position == node.position)
    #expect(projectedNode?.position == pendingPosition)
}

@Test
@MainActor
func pendingNodeMoveReconcilesAfterCanonicalWorkspaceMatches() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let node = WorkspaceGraphSnapshot.bootstrap.nodes.first!
    let pendingPosition = GraphPoint(x: node.position.x + 96, y: node.position.y + 64)

    controller.recordPendingNodeMove(nodeID: node.id, position: pendingPosition)
    controller.reconcilePendingGraphEdits(
        with: WorkspaceGraphSnapshot(
            workspaceID: WorkspaceGraphSnapshot.bootstrap.workspaceID,
            workspaceTitle: WorkspaceGraphSnapshot.bootstrap.workspaceTitle,
            nodes: WorkspaceGraphSnapshot.bootstrap.nodes.map { candidate in
                guard candidate.id == node.id else { return candidate }
                var moved = candidate
                moved.position = pendingPosition
                return moved
            },
            edges: WorkspaceGraphSnapshot.bootstrap.edges,
            lastUpdatedAt: WorkspaceGraphSnapshot.bootstrap.lastUpdatedAt
        )
    )

    #expect(controller.pendingGraphEditCount == 0)
    #expect(controller.canvasWorkspaceProjection == controller.workspace)
}

@Test
@MainActor
func canvasNativeCreateEnvelopeBuildersUseExplicitPositionAndEndpoints() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let sourceNode = WorkspaceGraphSnapshot.bootstrap.nodes[0]
    let targetNode = WorkspaceGraphSnapshot.bootstrap.nodes[1]

    let nodeEnvelope = controller.makeNodeCreateEnvelope(at: GraphPoint(x: 640, y: 420))
    let edgeEnvelope = controller.makeEdgeCreateEnvelope(
        sourceNodeID: sourceNode.id,
        targetNodeID: targetNode.id
    )

    #expect(nodeEnvelope.payload["action"]?.objectValue?["type"]?.stringValue == "node.create")
    #expect(nodeEnvelope.payload["action"]?.objectValue?["x"]?.numberValue == 640)
    #expect(nodeEnvelope.payload["action"]?.objectValue?["y"]?.numberValue == 420)

    #expect(edgeEnvelope?.payload["action"]?.objectValue?["type"]?.stringValue == "edge.create")
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["from_node_id"]?.stringValue == sourceNode.id)
    #expect(edgeEnvelope?.payload["action"]?.objectValue?["to_node_id"]?.stringValue == targetNode.id)
}

@Test
@MainActor
func selectedNodeDuplicateEnvelopeCopiesSharedDescriptorFieldsThroughNodeCreate() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let sourceNode = WorkspaceGraphSnapshot.bootstrap.nodes[0]

    let duplicateEnvelope = controller.makeSelectedNodeDuplicateEnvelope(selectedNodeID: sourceNode.id)
    let action = duplicateEnvelope?.payload["action"]?.objectValue

    #expect(action?["type"]?.stringValue == "node.create")
    #expect(action?["workspace_id"]?.stringValue == WorkspaceGraphSnapshot.bootstrap.workspaceID)
    #expect(action?["node_type"]?.stringValue == sourceNode.kind)
    #expect(action?["title"]?.stringValue == "\(sourceNode.title) Copy")
    #expect(action?["note"]?.stringValue == sourceNode.note)
    #expect(action?["x"]?.numberValue == sourceNode.position.x + 32)
    #expect(action?["y"]?.numberValue == sourceNode.position.y + 32)
    #expect(action?["w"]?.numberValue == sourceNode.size.x)
    #expect(action?["h"]?.numberValue == sourceNode.size.y)
    #expect(action?["is_focused"]?.boolValue == false)
    #expect(action?["correlation_id"]?.stringValue != nil)
}

@Test
@MainActor
func selectedEdgeDuplicateEnvelopeCopiesSharedDescriptorFieldsThroughEdgeCreate() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let sourceEdge = WorkspaceGraphSnapshot.bootstrap.edges[0]

    let duplicateEnvelope = controller.makeSelectedEdgeDuplicateEnvelope(selectedEdgeID: sourceEdge.id)
    let action = duplicateEnvelope?.payload["action"]?.objectValue

    #expect(action?["type"]?.stringValue == "edge.create")
    #expect(action?["workspace_id"]?.stringValue == WorkspaceGraphSnapshot.bootstrap.workspaceID)
    #expect(action?["from_node_id"]?.stringValue == sourceEdge.fromNodeID)
    #expect(action?["to_node_id"]?.stringValue == sourceEdge.toNodeID)
    #expect(action?["relation_type"]?.stringValue == sourceEdge.kind)
    #expect(action?["label"]?.stringValue == "\(sourceEdge.label) Copy")
    #expect(action?["source_url"]?.stringValue == sourceEdge.sourceURL)
    #expect(action?["source_anchor_text"]?.stringValue == sourceEdge.sourceAnchorText)
    #expect(action?["weakened"]?.boolValue == sourceEdge.weakened)
    #expect(action?["broken"]?.boolValue == sourceEdge.broken)
    #expect(action?["correlation_id"]?.stringValue != nil)
}

@Test
@MainActor
func graphCommandEnvelopeFactoryKeepsMutationRoutingInController() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let nodeSelection = GraphSelectionModel(selectedNodeID: WorkspaceGraphSnapshot.bootstrap.nodes[0].id)
    let edgeSelection = GraphSelectionModel(selectedEdgeID: WorkspaceGraphSnapshot.bootstrap.edges[0].id)

    let nodeDuplicate = controller.makeGraphCommandEnvelope(
        for: .duplicateSelectedNode,
        selection: nodeSelection
    )
    let edgeDuplicate = controller.makeGraphCommandEnvelope(
        for: .duplicateSelectedEdge,
        selection: edgeSelection
    )
    let nonGraphCommand = controller.makeGraphCommandEnvelope(
        for: .focusCanvas,
        selection: GraphSelectionModel()
    )

    #expect(nodeDuplicate?.payload["action"]?.objectValue?["type"]?.stringValue == "node.create")
    #expect(edgeDuplicate?.payload["action"]?.objectValue?["type"]?.stringValue == "edge.create")
    #expect(nonGraphCommand == nil)
}

@Test
@MainActor
func canvasDeleteCommandTargetsShellLocalSelectionOnly() {
    let nodeSelection = GraphSelectionModel(selectedNodeID: "node.a")
    let edgeSelection = GraphSelectionModel(selectedEdgeID: "edge.a")
    let emptySelection = GraphSelectionModel()

    #expect(GraphCanvasKeyboardCommand.deleteTarget(from: nodeSelection) == .node("node.a"))
    #expect(GraphCanvasKeyboardCommand.deleteTarget(from: edgeSelection) == .edge("edge.a"))
    #expect(GraphCanvasKeyboardCommand.deleteTarget(from: emptySelection) == nil)
}

@Test
@MainActor
func edgeCreateDispatchResultPromotesCreatedEdgeToShellLocalSelection() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let selection = GraphSelectionModel(selectedNodeID: "node.source")
    let presentation = KernelEventPresentation(
        event: makeWorldActionPresentationEvent(
            name: "edge.created",
            entityType: "edge",
            entityID: "edge.created.1"
        )
    )

    controller.applyPostDispatchSelection(
        actionType: "edge.create",
        action: ["type": .string("edge.create")],
        presentation: presentation,
        selection: selection
    )

    #expect(selection.selectedNodeID == nil)
    #expect(selection.selectedEdgeID == "edge.created.1")
    #expect(controller.selectedEdgeID == "edge.created.1")
}

private func makeWorldActionPresentationEvent(
    name: String,
    entityType: String,
    entityID: String
) -> KernelEnvelope {
    KernelEnvelope(
        kind: .event,
        messageName: "event.stream.item",
        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
        actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
        payload: [
            "kind": .string("world.action"),
            "payload": .object(
                [
                    "name": .string(name),
                    "target": .object(
                        [
                            "entity_type": .string(entityType),
                            "entity_id": .string(entityID),
                        ]
                    ),
                ]
            ),
        ]
    )
}

private func makeBridgeSupportHostScript(responsePayload: [String: Any]) throws -> URL {
    let scriptURL = FileManager.default.temporaryDirectory
        .appendingPathComponent("swift-shell-bridge-support-\(UUID().uuidString)")
        .appendingPathExtension("sh")

    let responseData = try JSONSerialization.data(withJSONObject: responsePayload, options: [])
    let responseText = String(decoding: responseData, as: UTF8.self)
    let script = """
    #!/bin/sh
    cat >/dev/null
    cat <<'EOF'
    \(responseText)
    EOF
    """

    try script.write(to: scriptURL, atomically: true, encoding: .utf8)
    try FileManager.default.setAttributes(
        [.posixPermissions: 0o755],
        ofItemAtPath: scriptURL.path
    )

    return scriptURL
}
