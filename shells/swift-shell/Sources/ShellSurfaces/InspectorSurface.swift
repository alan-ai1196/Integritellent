import KernelBridge
import SwiftUI

public struct InspectorNodeEditRequest: Sendable, Hashable {
    public var title: String
    public var kind: String
    public var position: GraphPoint
    public var size: GraphPoint

    public init(title: String, kind: String, position: GraphPoint, size: GraphPoint) {
        self.title = title
        self.kind = kind
        self.position = position
        self.size = size
    }
}

public struct InspectorEdgeEditRequest: Sendable, Hashable {
    public var label: String
    public var sourceURL: String?
    public var sourceAnchorText: String?
    public var weakened: Bool?
    public var broken: Bool?

    public init(
        label: String,
        sourceURL: String? = nil,
        sourceAnchorText: String? = nil,
        weakened: Bool? = nil,
        broken: Bool? = nil
    ) {
        self.label = label
        self.sourceURL = sourceURL
        self.sourceAnchorText = sourceAnchorText
        self.weakened = weakened
        self.broken = broken
    }

    public static func fromDraft(
        label: String,
        sourceURL: String,
        sourceAnchorText: String,
        weakened: Bool,
        broken: Bool
    ) -> InspectorEdgeEditRequest? {
        let normalizedLabel = label.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !normalizedLabel.isEmpty else {
            return nil
        }

        let normalizedSourceURL = sourceURL.trimmingCharacters(in: .whitespacesAndNewlines)
        let normalizedSourceAnchorText = sourceAnchorText.trimmingCharacters(in: .whitespacesAndNewlines)
        return InspectorEdgeEditRequest(
            label: normalizedLabel,
            sourceURL: normalizedSourceURL.isEmpty ? nil : normalizedSourceURL,
            sourceAnchorText: normalizedSourceAnchorText.isEmpty ? nil : normalizedSourceAnchorText,
            weakened: weakened,
            broken: broken
        )
    }
}

public struct InspectorSurface: View {
    public var selectedNode: NodeDescriptor?
    public var selectedEdge: EdgeDescriptor?
    public var capabilityCount: Int
    public var recentNodeEvents: [KernelEventPresentation]
    public var recentEdgeEvents: [KernelEventPresentation]
    public var onCreateNode: () -> Void
    public var onOpenTemplates: () -> Void
    public var onUpdateSelectedNode: (InspectorNodeEditRequest) -> Void
    public var onDeleteSelectedNode: () -> Void
    public var onUpdateSelectedEdge: (InspectorEdgeEditRequest) -> Void
    public var onDeleteSelectedEdge: () -> Void

    @State private var nodeTitleDraft = ""
    @State private var nodeKindDraft = ""
    @State private var nodeXDraft = ""
    @State private var nodeYDraft = ""
    @State private var nodeWidthDraft = ""
    @State private var nodeHeightDraft = ""
    @State private var edgeLabelDraft = ""
    @State private var edgeSourceURLDraft = ""
    @State private var edgeSourceAnchorTextDraft = ""
    @State private var edgeWeakenedDraft = false
    @State private var edgeBrokenDraft = false

    public init(
        selectedNode: NodeDescriptor?,
        selectedEdge: EdgeDescriptor? = nil,
        capabilityCount: Int,
        recentNodeEvents: [KernelEventPresentation],
        recentEdgeEvents: [KernelEventPresentation] = [],
        onCreateNode: @escaping () -> Void = {},
        onOpenTemplates: @escaping () -> Void = {},
        onUpdateSelectedNode: @escaping (InspectorNodeEditRequest) -> Void = { _ in },
        onDeleteSelectedNode: @escaping () -> Void = {},
        onUpdateSelectedEdge: @escaping (InspectorEdgeEditRequest) -> Void = { _ in },
        onDeleteSelectedEdge: @escaping () -> Void = {}
    ) {
        self.selectedNode = selectedNode
        self.selectedEdge = selectedEdge
        self.capabilityCount = capabilityCount
        self.recentNodeEvents = recentNodeEvents
        self.recentEdgeEvents = recentEdgeEvents
        self.onCreateNode = onCreateNode
        self.onOpenTemplates = onOpenTemplates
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
                    VStack(spacing: 14) {
                        ContentUnavailableView(
                            "No Selection",
                            systemImage: "cursorarrow.click",
                            description: Text("Select a node or edge, or create the first node to make this workspace editable.")
                        )

                        VStack(spacing: 8) {
                            Button {
                                onCreateNode()
                            } label: {
                                Label("Create Node", systemImage: "plus.square")
                                    .frame(maxWidth: .infinity)
                            }
                            .buttonStyle(.borderedProminent)

                            Button {
                                onOpenTemplates()
                            } label: {
                                Label("Open Templates", systemImage: "square.stack.3d.up")
                                    .frame(maxWidth: .infinity)
                            }
                        }
                        .controlSize(.large)
                    }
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
        .onChange(of: selectedNode?.kind) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedNode?.position.x) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedNode?.position.y) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedNode?.size.x) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedNode?.size.y) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.id) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.label) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.sourceURL) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.sourceAnchorText) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.weakened) { _, _ in
            syncDrafts()
        }
        .onChange(of: selectedEdge?.broken) { _, _ in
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

    var trimmedNodeKindDraft: String {
        nodeKindDraft.trimmingCharacters(in: .whitespacesAndNewlines)
    }

    var parsedNodeX: Double? {
        parseNumber(nodeXDraft)
    }

    var parsedNodeY: Double? {
        parseNumber(nodeYDraft)
    }

    var parsedNodeWidth: Double? {
        parseNumber(nodeWidthDraft)
    }

    var parsedNodeHeight: Double? {
        parseNumber(nodeHeightDraft)
    }

    var selectionSummary: InspectorSelectionSummary? {
        if let selectedEdge {
            var rows: [InspectorSelectionSummary.Row] = [
                .init(title: "Edge", value: selectedEdge.label.isEmpty ? selectedEdge.id : selectedEdge.label),
                .init(title: "Kind", value: selectedEdge.kind),
                .init(title: "From", value: selectedEdge.fromNodeID),
                .init(title: "To", value: selectedEdge.toNodeID),
                .init(title: "Weakened", value: selectedEdge.weakened ? "Yes" : "No"),
                .init(title: "Broken", value: selectedEdge.broken ? "Yes" : "No"),
                .init(title: "Identifier", value: selectedEdge.id),
            ]
            if let sourceURL = selectedEdge.sourceURL, !sourceURL.isEmpty {
                rows.insert(.init(title: "Source URL", value: sourceURL), at: 4)
            }
            if let sourceAnchorText = selectedEdge.sourceAnchorText, !sourceAnchorText.isEmpty {
                rows.insert(.init(title: "Source Anchor", value: sourceAnchorText), at: min(rows.count, 5))
            }
            return InspectorSelectionSummary(
                rows: rows,
                recentActivityTitle: "Recent Edge Activity",
                emptyActivityTitle: "No Edge Activity",
                emptyActivityDescription: "Bridge-backed edge actions for the selected edge will appear here.",
                activitySystemImage: "point.3.connected.trianglepath.dotted",
                recentEvents: recentEdgeEvents
            )
        }

        if let selectedNode {
            var rows: [InspectorSelectionSummary.Row] = [
                .init(title: "Node", value: selectedNode.title),
                .init(title: "Kind", value: selectedNode.kind),
                .init(title: "Capabilities", value: "\(selectedNode.capabilityIDs.count)"),
                .init(title: "Position", value: "\(Int(selectedNode.position.x)), \(Int(selectedNode.position.y))"),
                .init(title: "Identifier", value: selectedNode.id),
            ]
            if let url = selectedNode.url, !url.isEmpty {
                rows.insert(.init(title: "URL", value: url), at: 3)
            }
            if let note = selectedNode.note, !note.isEmpty {
                rows.insert(.init(title: "Note", value: note), at: min(rows.count, 4))
            }
            if let color = selectedNode.color, !color.isEmpty {
                rows.insert(.init(title: "Color", value: color), at: min(rows.count, 5))
            }
            return InspectorSelectionSummary(
                rows: rows,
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
        guard let nodeEditRequest else {
            return false
        }
        return !nodeEditRequest.isEquivalent(to: selectedNode)
    }

    var canSubmitEdgeUpdate: Bool {
        guard let edgeEditRequest else {
            return false
        }
        return !edgeEditRequest.isEquivalent(to: selectedEdge)
    }

    var nodeDetailInputsAreValid: Bool {
        parsedNodeX != nil &&
            parsedNodeY != nil &&
            parsedNodeWidth != nil &&
            parsedNodeHeight != nil &&
            (parsedNodeWidth ?? 0) > 0 &&
            (parsedNodeHeight ?? 0) > 0
    }

    var nodeEditRequest: InspectorNodeEditRequest? {
        guard let x = parsedNodeX,
              let y = parsedNodeY,
              let width = parsedNodeWidth,
              let height = parsedNodeHeight,
              !trimmedNodeTitleDraft.isEmpty,
              !trimmedNodeKindDraft.isEmpty,
              width > 0,
              height > 0 else {
            return nil
        }

        return InspectorNodeEditRequest(
            title: trimmedNodeTitleDraft,
            kind: trimmedNodeKindDraft,
            position: GraphPoint(x: x, y: y),
            size: GraphPoint(x: width, y: height)
        )
    }

    var edgeEditRequest: InspectorEdgeEditRequest? {
        InspectorEdgeEditRequest.fromDraft(
            label: edgeLabelDraft,
            sourceURL: edgeSourceURLDraft,
            sourceAnchorText: edgeSourceAnchorTextDraft,
            weakened: edgeWeakenedDraft,
            broken: edgeBrokenDraft
        )
    }

    func nodeEditGroup(_ selectedNode: NodeDescriptor) -> some View {
        GroupBox("Node Details") {
            VStack(alignment: .leading, spacing: 10) {
                LabeledContent("Title") {
                    TextField("Node title", text: $nodeTitleDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                        .onSubmit {
                            guard let nodeEditRequest, canSubmitNodeUpdate else {
                                return
                            }
                            onUpdateSelectedNode(nodeEditRequest)
                        }
                }

                LabeledContent("Kind") {
                    TextField("Node kind", text: $nodeKindDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                }

                nodeGeometryEditors

                if !nodeDetailInputsAreValid {
                    Text("Position and size must remain valid numbers before applying node detail edits.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }

                Text("Selection stays shell-local. Applying changes dispatches a bridge-backed node update against the shared graph.")
                    .font(.caption)
                    .foregroundStyle(.secondary)

                HStack(spacing: 8) {
                    Button("Apply Node Details") {
                        guard let nodeEditRequest else {
                            return
                        }
                        onUpdateSelectedNode(nodeEditRequest)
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
        GroupBox("Edge Details") {
            VStack(alignment: .leading, spacing: 10) {
                LabeledContent("Label") {
                    TextField("Edge label", text: $edgeLabelDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                        .onSubmit {
                            guard let edgeEditRequest, canSubmitEdgeUpdate else {
                                return
                            }
                            onUpdateSelectedEdge(edgeEditRequest)
                        }
                }

                LabeledContent("Source URL") {
                    TextField("Edge source URL", text: $edgeSourceURLDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                }

                LabeledContent("Source Anchor") {
                    TextField("Quoted anchor or citation text", text: $edgeSourceAnchorTextDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 140)
                }

                Toggle("Weakened", isOn: $edgeWeakenedDraft)
                Toggle("Broken", isOn: $edgeBrokenDraft)

                Text("Selection stays shell-local. Applying changes dispatches a bridge-backed edge update against the shared graph.")
                    .font(.caption)
                    .foregroundStyle(.secondary)

                HStack(spacing: 8) {
                    Button("Apply Edge Details") {
                        guard let edgeEditRequest else {
                            return
                        }
                        onUpdateSelectedEdge(edgeEditRequest)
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

    var nodeGeometryEditors: some View {
        VStack(alignment: .leading, spacing: 8) {
            LabeledContent("Position") {
                HStack(spacing: 8) {
                    TextField("X", text: $nodeXDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 64)
                    TextField("Y", text: $nodeYDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 64)
                }
            }

            LabeledContent("Size") {
                HStack(spacing: 8) {
                    TextField("Width", text: $nodeWidthDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 64)
                    TextField("Height", text: $nodeHeightDraft)
                        .textFieldStyle(.roundedBorder)
                        .frame(minWidth: 64)
                }
            }
        }
    }

    func syncDrafts() {
        if let selectedNode {
            nodeTitleDraft = selectedNode.title
            nodeKindDraft = selectedNode.kind
            nodeXDraft = formatNumber(selectedNode.position.x)
            nodeYDraft = formatNumber(selectedNode.position.y)
            nodeWidthDraft = formatNumber(selectedNode.size.x)
            nodeHeightDraft = formatNumber(selectedNode.size.y)
        } else {
            nodeTitleDraft = ""
            nodeKindDraft = ""
            nodeXDraft = ""
            nodeYDraft = ""
            nodeWidthDraft = ""
            nodeHeightDraft = ""
        }

        if let selectedEdge {
            edgeLabelDraft = selectedEdge.label
            edgeSourceURLDraft = selectedEdge.sourceURL ?? ""
            edgeSourceAnchorTextDraft = selectedEdge.sourceAnchorText ?? ""
            edgeWeakenedDraft = selectedEdge.weakened
            edgeBrokenDraft = selectedEdge.broken
        } else {
            edgeLabelDraft = ""
            edgeSourceURLDraft = ""
            edgeSourceAnchorTextDraft = ""
            edgeWeakenedDraft = false
            edgeBrokenDraft = false
        }
    }

    func parseNumber(_ value: String) -> Double? {
        let trimmedValue = value.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedValue.isEmpty else {
            return nil
        }
        return Double(trimmedValue)
    }

    func formatNumber(_ value: Double) -> String {
        if value.rounded() == value {
            return String(Int(value))
        }
        return String(value)
    }
}

private extension InspectorNodeEditRequest {
    func isEquivalent(to node: NodeDescriptor?) -> Bool {
        guard let node else {
            return false
        }

        return title == node.title &&
            kind == node.kind &&
            position == node.position &&
            size == node.size
    }
}

private extension InspectorEdgeEditRequest {
    func isEquivalent(to edge: EdgeDescriptor?) -> Bool {
        guard let edge else {
            return false
        }

        return label == edge.label &&
            sourceURL == edge.sourceURL &&
            sourceAnchorText == edge.sourceAnchorText &&
            weakened == edge.weakened &&
            broken == edge.broken
    }
}
