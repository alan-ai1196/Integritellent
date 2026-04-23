import Foundation
import KernelBridge
import ShellSurfaces
import SwiftShellApp
import Testing

@Test
func shellDiagnosticsSummaryProjectsBridgeDiagnosticsAndObservedPreviewFallbacks() {
    let boundary = KernelBridgeBoundaryDescriptor(
        transportKind: "subprocess-flat-transport",
        contractVersion: "swift-shell-bridge-host-1",
        notes: "Uses a bridge host for shared surfaces and preview for unsupported paths."
    )
    let diagnostics = BridgeDiagnosticsDescriptor.subprocessHost(
        hostURL: URL(fileURLWithPath: "/tmp/IntegritellentSwiftShellBridgeHost"),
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
    #expect(summary.bridgeHostPath == "/tmp/IntegritellentSwiftShellBridgeHost")
    #expect(summary.bridgeBoundaryTransportKind == "subprocess-flat-transport")
    #expect(summary.bridgeContractVersion == "swift-shell-bridge-host-1")
    #expect(summary.bridgeBackedOperationCount > 0)
    #expect(summary.previewFallbackOperationCount > 0)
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
