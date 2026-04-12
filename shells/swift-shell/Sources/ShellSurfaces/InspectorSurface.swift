import KernelBridge
import SwiftUI

public struct InspectorSurface: View {
    public var selectedNode: NodeDescriptor?
    public var capabilityCount: Int
    public var recentNodeEvents: [KernelEventPresentation]

    public init(
        selectedNode: NodeDescriptor?,
        capabilityCount: Int,
        recentNodeEvents: [KernelEventPresentation]
    ) {
        self.selectedNode = selectedNode
        self.capabilityCount = capabilityCount
        self.recentNodeEvents = recentNodeEvents
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Inspector")
                    .font(.headline)

                if let selectedNode {
                    GroupBox("Selection Summary") {
                        VStack(alignment: .leading, spacing: 8) {
                            LabeledContent("Node", value: selectedNode.title)
                            LabeledContent("Kind", value: selectedNode.kind)
                            LabeledContent("Capabilities", value: "\(selectedNode.capabilityIDs.count)")
                            LabeledContent("Position", value: "\(Int(selectedNode.position.x)), \(Int(selectedNode.position.y))")
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }

                    GroupBox("Recent Node Activity") {
                        if recentNodeEvents.isEmpty {
                            ContentUnavailableView(
                                "No Node Activity",
                                systemImage: "scope",
                                description: Text("Bridge-backed node actions for the selected node will appear here.")
                            )
                            .frame(maxWidth: .infinity)
                        } else {
                            VStack(alignment: .leading, spacing: 8) {
                                ForEach(Array(recentNodeEvents.enumerated()), id: \.offset) { _, event in
                                    KernelEventPresentationRow(presentation: event)
                                }
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                        }
                    }
                } else {
                    ContentUnavailableView(
                        "No Node Selected",
                        systemImage: "cursorarrow.click",
                        description: Text("Select a node from the graph canvas to inspect shell-projected details and recent activity.")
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
