import KernelBridge
import SwiftUI

public struct InspectorSurface: View {
    public var selectedNode: NodeDescriptor?
    public var capabilityCount: Int

    public init(selectedNode: NodeDescriptor?, capabilityCount: Int) {
        self.selectedNode = selectedNode
        self.capabilityCount = capabilityCount
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Inspector")
                .font(.headline)

            if let selectedNode {
                DetailRow(title: "Node", value: selectedNode.title)
                DetailRow(title: "Kind", value: selectedNode.kind)
                DetailRow(title: "Capabilities", value: "\(selectedNode.capabilityIDs.count)")
                DetailRow(title: "Position", value: "\(Int(selectedNode.position.x)), \(Int(selectedNode.position.y))")
            } else {
                Text("Select a node from the graph canvas to inspect shell-projected details.")
                    .foregroundStyle(.secondary)
            }

            Divider()

            DetailRow(title: "Known capabilities", value: "\(capabilityCount)")
            DetailRow(title: "Bridge rule", value: "Shell consumes descriptors only")
            Spacer()
        }
        .padding()
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

private struct DetailRow: View {
    var title: String
    var value: String

    var body: some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title)
                .font(.caption)
                .foregroundStyle(.secondary)
            Text(value)
        }
    }
}
