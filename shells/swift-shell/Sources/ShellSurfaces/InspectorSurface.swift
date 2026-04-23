import KernelBridge
import SwiftUI

public struct InspectorSurface: View {
    public var selectedNode: NodeDescriptor?
    public var selectedEdge: EdgeDescriptor?
    public var capabilityCount: Int
    public var recentNodeEvents: [KernelEventPresentation]
    public var recentEdgeEvents: [KernelEventPresentation]
    public var onUpdateSelectedNode: (String) -> Void
    public var onDeleteSelectedNode: () -> Void
    public var onUpdateSelectedEdge: (String) -> Void
    public var onDeleteSelectedEdge: () -> Void

    @State private var nodeTitleDraft = ""
    @State private var edgeLabelDraft = ""

    public init(
        selectedNode: NodeDescriptor?,
        selectedEdge: EdgeDescriptor? = nil,
        capabilityCount: Int,
        recentNodeEvents: [KernelEventPresentation],
        recentEdgeEvents: [KernelEventPresentation] = [],
        onUpdateSelectedNode: @escaping (String) -> Void = { _ in },
        onDeleteSelectedNode: @escaping () -> Void = {},
        onUpdateSelectedEdge: @escaping (String) -> Void = { _ in },
        onDeleteSelectedEdge: @escaping () -> Void = {}
    ) {
        self.selectedNode = selectedNode
        self.selectedEdge = selectedEdge
        self.capabilityCount = capabilityCount
        self.recentNodeEvents = recentNodeEvents
        self.recentEdgeEvents = recentEdgeEvents
        self.onUpdateSelectedNode = onUpdateSelectedNode
        self.onDeleteSelectedNode = onDeleteSelectedNode
        self.onUpdateSelectedEdge = onUpdateSelectedEdge
        self.onDeleteSelectedEdge = onDeleteSelectedEdge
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

                    if let selectedNode {
                        nodeEditGroup(selectedNode)
                    } else if let selectedEdge {
                        edgeEditGroup(selectedEdge)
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
        .onAppear(perform: syncDrafts)
        .onChange(of: selectedNode?.id) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedNode?.title) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.id) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.label) { _, _ in
            syncDrafts()
        }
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
    var trimmedNodeTitleDraft: String {
        nodeTitleDraft.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    var trimmedEdgeLabelDraft: String {
        edgeLabelDraft.trimmingCharacters(in: .whitespacesAndNewlines)
    }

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

    var canSubmitNodeUpdate: Bool {
        guard let selectedNode else {
            return false
        }
        return !trimmedNodeTitleDraft.isEmpty && trimmedNodeTitleDraft != selectedNode.title
    }

    var canSubmitEdgeUpdate: Bool {
        guard let selectedEdge else {
            return false
        }
        return !trimmedEdgeLabelDraft.isEmpty && trimmedEdgeLabelDraft != selectedEdge.label
    }

    func nodeEditGroup(_ selectedNode: NodeDescriptor) -> some View {
        GroupBox("Node Actions") {
            VStack(alignment: .leading, spacing: 10) {
                LabeledContent("Title") {
                    TextField("Node title", text: $nodeTitleDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                        .onSubmit {
                            guard canSubmitNodeUpdate else {
                                return
                            }
                            onUpdateSelectedNode(trimmedNodeTitleDraft)
                        }
                }

                Text("Selection stays shell-local. Applying changes dispatches a bridge-backed node update against the shared graph.")
                    .font(.caption)
                    .foregroundStyle(.secondary)

                HStack(spacing: 8) {
                    Button("Apply Title") {
                        onUpdateSelectedNode(trimmedNodeTitleDraft)
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(!canSubmitNodeUpdate)

                    Button("Delete Node", role: .destructive) {
                        onDeleteSelectedNode()
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    func edgeEditGroup(_ selectedEdge: EdgeDescriptor) -> some View {
        GroupBox("Edge Actions") {
            VStack(alignment: .leading, spacing: 10) {
                LabeledContent("Label") {
                    TextField("Edge label", text: $edgeLabelDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                        .onSubmit {
                            guard canSubmitEdgeUpdate else {
                                return
                            }
                            onUpdateSelectedEdge(trimmedEdgeLabelDraft)
                        }
                }

                Text("Selection stays shell-local. Applying changes dispatches a bridge-backed edge update against the shared graph.")
                    .font(.caption)
                    .foregroundStyle(.secondary)

                HStack(spacing: 8) {
                    Button("Apply Label") {
                        onUpdateSelectedEdge(trimmedEdgeLabelDraft)
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(!canSubmitEdgeUpdate)

                    Button("Delete Edge", role: .destructive) {
                        onDeleteSelectedEdge()
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
        }
    }

    func syncDrafts() {
        if let selectedNode {
            nodeTitleDraft = selectedNode.title
        } else {
            nodeTitleDraft = ""
        }

        if let selectedEdge {
            edgeLabelDraft = selectedEdge.label
        } else {
            edgeLabelDraft = ""
        }
    }
}
