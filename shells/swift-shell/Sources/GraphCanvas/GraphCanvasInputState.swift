import Observation

public enum GraphHitTarget: Equatable {
    case canvas
    case node(String)
    case edge(String)
}

@Observable
public final class GraphCanvasInputState {
    public var hoveredTarget: GraphHitTarget
    public var isKeyboardNavigating: Bool

    public init(hoveredTarget: GraphHitTarget = .canvas, isKeyboardNavigating: Bool = false) {
        self.hoveredTarget = hoveredTarget
        self.isKeyboardNavigating = isKeyboardNavigating
    }
}
