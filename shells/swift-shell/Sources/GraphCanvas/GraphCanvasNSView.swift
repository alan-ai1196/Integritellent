import AppKit
import KernelBridge

public final class GraphCanvasNSView: NSView {
    private var workspace: WorkspaceGraphSnapshot = .bootstrap
    private var camera = GraphCameraModel()
    private var selection = GraphSelectionModel()
    private var inputState = GraphCanvasInputState()
    private var onSelectionChanged: (@MainActor (String?) -> Void)?
    private var activeTrackingArea: NSTrackingArea?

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
        onSelectionChanged: @escaping @MainActor (String?) -> Void
    ) {
        self.workspace = workspace
        self.camera = camera
        self.selection = selection
        self.inputState = inputState
        self.onSelectionChanged = onSelectionChanged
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
        inputState.pressedTarget = hitTarget
        applyHoverTarget(hitTarget)
        applySelectionTarget(hitTarget)

        Task { @MainActor in
            onSelectionChanged?(selection.selectedNodeID)
        }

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
            guard let source = workspace.nodes.first(where: { $0.id == edge.fromNodeID }),
                  let target = workspace.nodes.first(where: { $0.id == edge.toNodeID }) else {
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
            GraphCanvasRendering.nodeRect(for: node, camera: camera).contains(point)
        }
    }

    private func hitTestEdge(at point: CGPoint) -> EdgeDescriptor? {
        workspace.edges.first { edge in
            guard let source = workspace.nodes.first(where: { $0.id == edge.fromNodeID }),
                  let target = workspace.nodes.first(where: { $0.id == edge.toNodeID }) else {
                return false
            }

            let path = GraphCanvasRendering.edgePath(from: source, to: target, camera: camera)
            return GraphCanvasRendering.distanceFromPoint(point, to: path) <= 12
        }
    }

    private func midpoint(_ lhs: CGPoint, _ rhs: CGPoint) -> CGPoint {
        CGPoint(x: (lhs.x + rhs.x) * 0.5, y: (lhs.y + rhs.y) * 0.5)
    }

    private func applySelectionTarget(_ target: GraphHitTarget) {
        selection.applySelectionTarget(target)
    }

    private func applyHoverTarget(_ target: GraphHitTarget) {
        inputState.hoveredTarget = target
        selection.applyHoverTarget(target)
    }
}
