import KernelBridge
import SwiftUI

public struct InspectorSurface: View {
    public var selectedNode: NodeDescriptor?
    public var selectedEdge: EdgeDescriptor?
    public var capabilityCount: Int
    public var recentNodeEvents: [KernelEventPresentation]
    public var recentEdgeEvents: [KernelEventPresentation]

    public init(
        selectedNode: NodeDescriptor?,
        selectedEdge: EdgeDescriptor? = nil,
        capabilityCount: Int,
        recentNodeEvents: [KernelEventPresentation],
        recentEdgeEvents: [KernelEventPresentation] = []
    ) {
        self.selectedNode = selectedNode
        self.selectedEdge = selectedEdge
        self.capabilityCount = capabilityCount
        self.recentNodeEvents = recentNodeEvents
        self.recentEdgeEvents = recentEdgeEvents
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Inspector")
                    .font(.headline)

                if let selection = selectionSummary {
                    GroupBox("Selection Summary") {
                        VStack(alignment: .leading, spacing: 8) {
                            ForEach(selection.rows) { row in
                                LabeledContent(row.title, value: row.value)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }

                    GroupBox(selection.recentActivityTitle) {
                        if selection.recentEvents.isEmpty {
                            ContentUnavailableView(
                                selection.emptyActivityTitle,
                                systemImage: selection.activitySystemImage,
                                description: Text(selection.emptyActivityDescription)
                            )
                            .frame(maxWidth: .infinity)
                        } else {
                            VStack(alignment: .leading, spacing: 8) {
                                ForEach(Array(selection.recentEvents.enumerated()), id: \.offset) { _, event in
                                    KernelEventPresentationRow(presentation: event)
                                }
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                        }
                    }
                } else {
                    ContentUnavailableView(
                        "No Selection",
                        systemImage: "cursorarrow.click",
                        description: Text("Select a node or edge from the graph canvas to inspect shell-projected details and recent activity.")
                    )
                    .frame(maxWidth: .infinity)
                }

                GroupBox("Bridge Rules") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Known capabilities", value: "\(capabilityCount)")
                        LabeledContent("Bridge rule", value: "Shell consumes descriptors only")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding()
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

private struct InspectorSelectionSummary {
    struct Row: Identifiable {
        let id = UUID()
        let title: String
        let value: String
    }

    let rows: [Row]
    let recentActivityTitle: String
    let emptyActivityTitle: String
    let emptyActivityDescription: String
    let activitySystemImage: String
    let recentEvents: [KernelEventPresentation]
}

private extension InspectorSurface {
    var selectionSummary: InspectorSelectionSummary? {
        if let selectedEdge {
            return InspectorSelectionSummary(
                rows: [
                    .init(title: "Edge", value: selectedEdge.label.isEmpty ? selectedEdge.id : selectedEdge.label),
                    .init(title: "Kind", value: selectedEdge.kind),
                    .init(title: "From", value: selectedEdge.fromNodeID),
                    .init(title: "To", value: selectedEdge.toNodeID),
                    .init(title: "Identifier", value: selectedEdge.id),
                ],
                recentActivityTitle: "Recent Edge Activity",
                emptyActivityTitle: "No Edge Activity",
                emptyActivityDescription: "Bridge-backed edge actions for the selected edge will appear here.",
                activitySystemImage: "point.3.connected.trianglepath.dotted",
                recentEvents: recentEdgeEvents
            )
        }

        if let selectedNode {
            return InspectorSelectionSummary(
                rows: [
                    .init(title: "Node", value: selectedNode.title),
                    .init(title: "Kind", value: selectedNode.kind),
                    .init(title: "Capabilities", value: "\(selectedNode.capabilityIDs.count)"),
                    .init(title: "Position", value: "\(Int(selectedNode.position.x)), \(Int(selectedNode.position.y))"),
                    .init(title: "Identifier", value: selectedNode.id),
                ],
                recentActivityTitle: "Recent Node Activity",
                emptyActivityTitle: "No Node Activity",
                emptyActivityDescription: "Bridge-backed node actions for the selected node will appear here.",
                activitySystemImage: "scope",
                recentEvents: recentNodeEvents
            )
        }

        return nil
    }
}
