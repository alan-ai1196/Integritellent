import Observation

public enum GraphHitTarget: Equatable {
    case canvas
    case node(String)
    case edge(String)
}

@Observable
public final class GraphCanvasInputState {
    public var hoveredTarget: GraphHitTarget
    public var pressedTarget: GraphHitTarget
    public var isKeyboardNavigating: Bool

    public init(
        hoveredTarget: GraphHitTarget = .canvas,
        pressedTarget: GraphHitTarget = .canvas,
        isKeyboardNavigating: Bool = false
    ) {
        self.hoveredTarget = hoveredTarget
        self.pressedTarget = pressedTarget
        self.isKeyboardNavigating = isKeyboardNavigating
    }

    public var hoveredNodeID: String? {
        if case .node(let nodeID) = hoveredTarget {
            return nodeID
        }
        return nil
    }

    public var hoveredEdgeID: String? {
        if case .edge(let edgeID) = hoveredTarget {
            return edgeID
        }
        return nil
    }
}
