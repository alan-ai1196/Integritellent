import AppKit
import KernelBridge

public final class GraphCanvasNSView: NSView {
    private static let dragCommitThreshold: CGFloat = 4

    private struct NodeDragPreview {
        var nodeID: String
        var originalPosition: GraphPoint
        var previewPosition: GraphPoint
        var startLocation: CGPoint

        var hasCommittedMove: Bool {
            originalPosition != previewPosition
        }
    }

    private var workspace: WorkspaceGraphSnapshot = .bootstrap
    private var camera = GraphCameraModel()
    private var selection = GraphSelectionModel()
    private var inputState = GraphCanvasInputState()
    private var onSelectionChanged: (@MainActor (String?) -> Void)?
    private var onNodeMoveCommitted: (@MainActor (String, GraphPoint) -> Void)?
    private var onNodeCreateRequested: (@MainActor (GraphPoint) -> Void)?
    private var onEdgeCreateRequested: (@MainActor (String, String) -> Void)?
    private var onDeleteSelectionRequested: (@MainActor (GraphHitTarget) -> Void)?
    private var activeTrackingArea: NSTrackingArea?
    private var dragPreview: NodeDragPreview?
    private var mouseDownLocation: CGPoint?

    public override var isFlipped: Bool {
        true
    }

    public override var acceptsFirstResponder: Bool {
        true
    }

    public func updateScene(
        workspace: WorkspaceGraphSnapshot,
        camera: GraphCameraModel,
        selection: GraphSelectionModel,
        inputState: GraphCanvasInputState,
        onSelectionChanged: @escaping @MainActor (String?) -> Void,
        onNodeMoveCommitted: @escaping @MainActor (String, GraphPoint) -> Void,
        onNodeCreateRequested: @escaping @MainActor (GraphPoint) -> Void,
        onEdgeCreateRequested: @escaping @MainActor (String, String) -> Void,
        onDeleteSelectionRequested: @escaping @MainActor (GraphHitTarget) -> Void
    ) {
        self.workspace = workspace
        self.camera = camera
        self.selection = selection
        self.inputState = inputState
        self.onSelectionChanged = onSelectionChanged
        self.onNodeMoveCommitted = onNodeMoveCommitted
        self.onNodeCreateRequested = onNodeCreateRequested
        self.onEdgeCreateRequested = onEdgeCreateRequested
        self.onDeleteSelectionRequested = onDeleteSelectionRequested
        reconcileDragPreview(with: workspace)
        needsDisplay = true
    }

    public override func updateTrackingAreas() {
        super.updateTrackingAreas()

        if let activeTrackingArea {
            removeTrackingArea(activeTrackingArea)
        }

        let trackingArea = NSTrackingArea(
            rect: bounds,
            options: [.activeInKeyWindow, .mouseMoved, .mouseEnteredAndExited, .inVisibleRect],
            owner: self,
            userInfo: nil
        )
        addTrackingArea(trackingArea)
        activeTrackingArea = trackingArea
    }

    public override func draw(_ dirtyRect: NSRect) {
        NSColor.windowBackgroundColor.setFill()
        dirtyRect.fill()
        drawGrid(in: dirtyRect)
        drawEdges()
        drawNodes()
    }

    public override func mouseDown(with event: NSEvent) {
        window?.makeFirstResponder(self)
        let point = convert(event.locationInWindow, from: nil)
        let hitTarget = hitTarget(at: point)
        let previousSelectedNodeID = selection.selectedNodeID

        if handleCreationGesture(
            event: event,
            point: point,
            hitTarget: hitTarget,
            previousSelectedNodeID: previousSelectedNodeID
        ) {
            needsDisplay = true
            return
        }

        mouseDownLocation = point
        dragPreview = nil
        inputState.pressedTarget = hitTarget
        applyHoverTarget(hitTarget)
        applySelectionTarget(hitTarget)

        Task { @MainActor in
            onSelectionChanged?(selection.selectedNodeID)
        }

        needsDisplay = true
    }

    public override func mouseDragged(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        updateDragPreview(at: point)
        needsDisplay = true
    }

    public override func mouseUp(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        let releaseTarget = hitTarget(at: point)
        finishDragPreview()
        applyHoverTarget(releaseTarget)
        inputState.pressedTarget = .canvas
        mouseDownLocation = nil
        needsDisplay = true
    }

    public override func scrollWheel(with event: NSEvent) {
        camera.offset.x -= event.scrollingDeltaX
        camera.offset.y -= event.scrollingDeltaY
        needsDisplay = true
    }

    public override func magnify(with event: NSEvent) {
        camera.zoom = max(0.4, min(2.5, camera.zoom + event.magnification))
        needsDisplay = true
    }

    public override func mouseMoved(with event: NSEvent) {
        let point = convert(event.locationInWindow, from: nil)
        applyHoverTarget(hitTarget(at: point))
        needsDisplay = true
    }

    public override func mouseExited(with event: NSEvent) {
        super.mouseExited(with: event)
        applyHoverTarget(.canvas)
        needsDisplay = true
    }

    public override func keyDown(with event: NSEvent) {
        inputState.isKeyboardNavigating = true

        switch event.keyCode {
        case 51, 117:
            if let deleteTarget = GraphCanvasKeyboardCommand.deleteTarget(from: selection) {
                Task { @MainActor in
                    onDeleteSelectionRequested?(deleteTarget)
                }
            } else {
                super.keyDown(with: event)
            }
            return
        case 123:
            camera.offset.x += 24
        case 124:
            camera.offset.x -= 24
        case 125:
            camera.offset.y -= 24
        case 126:
            camera.offset.y += 24
        default:
            if event.charactersIgnoringModifiers == "0" {
                camera.zoom = 1.0
                camera.offset = CGPoint(x: 48, y: 48)
            } else {
                super.keyDown(with: event)
                return
            }
        }

        needsDisplay = true
    }

    private func drawGrid(in rect: CGRect) {
        let step = max(24, 72 * camera.zoom)
        let path = NSBezierPath()

        for x in stride(from: rect.minX.truncatingRemainder(dividingBy: step), through: rect.maxX, by: step) {
            path.move(to: CGPoint(x: x, y: rect.minY))
            path.line(to: CGPoint(x: x, y: rect.maxY))
        }

        for y in stride(from: rect.minY.truncatingRemainder(dividingBy: step), through: rect.maxY, by: step) {
            path.move(to: CGPoint(x: rect.minX, y: y))
            path.line(to: CGPoint(x: rect.maxX, y: y))
        }

        NSColor.gridColor.withAlphaComponent(0.18).setStroke()
        path.lineWidth = 1
        path.stroke()
    }

    private func drawEdges() {
        for edge in workspace.edges {
            guard let source = nodeDescriptor(for: edge.fromNodeID),
                  let target = nodeDescriptor(for: edge.toNodeID) else {
                continue
            }

            let path = GraphCanvasRendering.edgePath(from: source, to: target, camera: camera)
            let isSelectedEdge = selection.selectedEdgeID == edge.id
            let isHoveredEdge = selection.hoveredEdgeID == edge.id
            let strokeColor: NSColor

            if isSelectedEdge {
                strokeColor = .controlAccentColor
            } else if isHoveredEdge {
                strokeColor = .selectedControlColor
            } else {
                strokeColor = .separatorColor
            }

            strokeColor.withAlphaComponent(isSelectedEdge ? 0.95 : isHoveredEdge ? 0.85 : 0.6).setStroke()
            path.lineWidth = isSelectedEdge ? 4 : isHoveredEdge ? 3 : 2
            path.stroke()

            let labelPoint = midpoint(
                GraphCanvasRendering.nodeCenter(for: source, camera: camera),
                GraphCanvasRendering.nodeCenter(for: target, camera: camera)
            )
            let attributes: [NSAttributedString.Key: Any] = [
                .foregroundColor: isSelectedEdge ? NSColor.controlAccentColor : isHoveredEdge ? NSColor.selectedControlColor : NSColor.secondaryLabelColor,
                .font: NSFont.systemFont(ofSize: 11, weight: .medium),
            ]
            NSString(string: edge.label).draw(at: labelPoint, withAttributes: attributes)
        }
    }

    private func drawNodes() {
        for node in workspace.nodes {
            let node = previewedNode(from: node)
            let rect = GraphCanvasRendering.nodeRect(for: node, camera: camera)
            let selected = selection.selectedNodeID == node.id
            let hovered = selection.hoveredNodeID == node.id
            let background = selected
                ? NSColor.controlAccentColor.withAlphaComponent(0.2)
                : hovered ? NSColor.selectedControlColor.withAlphaComponent(0.12) : NSColor.controlBackgroundColor
            let border = selected ? NSColor.controlAccentColor : hovered ? NSColor.selectedControlColor : NSColor.separatorColor

            let path = NSBezierPath(roundedRect: rect, xRadius: 14, yRadius: 14)
            background.setFill()
            path.fill()
            border.setStroke()
            path.lineWidth = selected ? 2.5 : 1
            path.stroke()

            let titleAttributes: [NSAttributedString.Key: Any] = [
                .foregroundColor: NSColor.labelColor,
                .font: NSFont.systemFont(ofSize: 14, weight: .semibold),
            ]
            let kindAttributes: [NSAttributedString.Key: Any] = [
                .foregroundColor: NSColor.secondaryLabelColor,
                .font: NSFont.systemFont(ofSize: 11, weight: .regular),
            ]

            NSString(string: node.title).draw(
                at: CGPoint(x: rect.minX + 16, y: rect.minY + 18),
                withAttributes: titleAttributes
            )
            NSString(string: node.kind).draw(
                at: CGPoint(x: rect.minX + 16, y: rect.minY + 42),
                withAttributes: kindAttributes
            )
        }
    }

    private func hitTarget(at point: CGPoint) -> GraphHitTarget {
        if let node = hitTestNode(at: point) {
            return .node(node.id)
        }

        if let edge = hitTestEdge(at: point) {
            return .edge(edge.id)
        }

        return .canvas
    }

    private func hitTestNode(at point: CGPoint) -> NodeDescriptor? {
        workspace.nodes.reversed().first { node in
            GraphCanvasRendering.nodeRect(for: previewedNode(from: node), camera: camera).contains(point)
        }
    }

    private func hitTestEdge(at point: CGPoint) -> EdgeDescriptor? {
        workspace.edges.first { edge in
            guard let source = nodeDescriptor(for: edge.fromNodeID),
                  let target = nodeDescriptor(for: edge.toNodeID) else {
                return false
            }

            let path = GraphCanvasRendering.edgePath(from: source, to: target, camera: camera)
            return GraphCanvasRendering.distanceFromPoint(point, to: path) <= 12
        }
    }

    private func midpoint(_ lhs: CGPoint, _ rhs: CGPoint) -> CGPoint {
        CGPoint(x: (lhs.x + rhs.x) * 0.5, y: (lhs.y + rhs.y) * 0.5)
    }

    private func graphPoint(for viewPoint: CGPoint) -> GraphPoint {
        let safeZoom = max(camera.zoom, 0.001)
        return GraphPoint(
            x: Double((viewPoint.x - camera.offset.x) / safeZoom),
            y: Double((viewPoint.y - camera.offset.y) / safeZoom)
        )
    }

    private func previewedNode(from node: NodeDescriptor) -> NodeDescriptor {
        guard let dragPreview, dragPreview.nodeID == node.id else {
            return node
        }

        var previewedNode = node
        previewedNode.position = dragPreview.previewPosition
        return previewedNode
    }

    private func nodeDescriptor(for nodeID: String) -> NodeDescriptor? {
        workspace.nodes.first(where: { $0.id == nodeID }).map(previewedNode(from:))
    }

    private func reconcileDragPreview(with workspace: WorkspaceGraphSnapshot) {
        guard let dragPreview else {
            return
        }

        guard workspace.nodes.contains(where: { $0.id == dragPreview.nodeID }) else {
            self.dragPreview = nil
            return
        }
    }

    private func updateDragPreview(at point: CGPoint) {
        guard case .node(let nodeID) = inputState.pressedTarget,
              selection.selectedNodeID == nodeID,
              let startLocation = mouseDownLocation,
              let node = workspace.nodes.first(where: { $0.id == nodeID }) else {
            return
        }

        let delta = CGPoint(x: point.x - startLocation.x, y: point.y - startLocation.y)
        guard hypot(delta.x, delta.y) >= Self.dragCommitThreshold else {
            return
        }

        let basePreview = dragPreview ?? NodeDragPreview(
            nodeID: nodeID,
            originalPosition: node.position,
            previewPosition: node.position,
            startLocation: startLocation
        )
        let graphDeltaX = Double(delta.x / max(camera.zoom, 0.001))
        let graphDeltaY = Double(delta.y / max(camera.zoom, 0.001))

        dragPreview = NodeDragPreview(
            nodeID: basePreview.nodeID,
            originalPosition: basePreview.originalPosition,
            previewPosition: GraphPoint(
                x: basePreview.originalPosition.x + graphDeltaX,
                y: basePreview.originalPosition.y + graphDeltaY
            ),
            startLocation: basePreview.startLocation
        )
    }

    private func finishDragPreview() {
        guard let dragPreview else {
            return
        }

        defer { self.dragPreview = nil }

        guard dragPreview.hasCommittedMove else {
            return
        }

        Task { @MainActor in
            onNodeMoveCommitted?(dragPreview.nodeID, dragPreview.previewPosition)
        }
    }

    private func handleCreationGesture(
        event: NSEvent,
        point: CGPoint,
        hitTarget: GraphHitTarget,
        previousSelectedNodeID: String?
    ) -> Bool {
        if event.clickCount == 2, case .canvas = hitTarget {
            applyHoverTarget(.canvas)
            applySelectionTarget(.canvas)
            inputState.pressedTarget = .canvas
            mouseDownLocation = nil
            dragPreview = nil

            Task { @MainActor in
                onSelectionChanged?(selection.selectedNodeID)
                onNodeCreateRequested?(graphPoint(for: point))
            }
            return true
        }

        if event.modifierFlags.intersection([.option, .command]) == [.option, .command],
           case .node(let targetNodeID) = hitTarget,
           let sourceNodeID = previousSelectedNodeID,
           sourceNodeID != targetNodeID {
            applyHoverTarget(hitTarget)
            applySelectionTarget(hitTarget)
            inputState.pressedTarget = .canvas
            mouseDownLocation = nil
            dragPreview = nil

            Task { @MainActor in
                onSelectionChanged?(selection.selectedNodeID)
                onEdgeCreateRequested?(sourceNodeID, targetNodeID)
            }
            return true
        }

        return false
    }

    private func applySelectionTarget(_ target: GraphHitTarget) {
        selection.applySelectionTarget(target)
    }

    private func applyHoverTarget(_ target: GraphHitTarget) {
        inputState.hoveredTarget = target
        selection.applyHoverTarget(target)
    }
}
