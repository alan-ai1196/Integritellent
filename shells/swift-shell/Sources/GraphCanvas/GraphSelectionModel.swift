import Observation

@Observable
public final class GraphSelectionModel {
    public var selectedNodeID: String? {
        didSet {
            if selectedNodeID != nil {
                selectedEdgeID = nil
            }
        }
    }
    public var selectedEdgeID: String? {
        didSet {
            if selectedEdgeID != nil {
                selectedNodeID = nil
            }
        }
    }
    public var hoveredNodeID: String? {
        didSet {
            if hoveredNodeID != nil {
                hoveredEdgeID = nil
            }
        }
    }
    public var hoveredEdgeID: String? {
        didSet {
            if hoveredEdgeID != nil {
                hoveredNodeID = nil
            }
        }
    }

    public init(
        selectedNodeID: String? = nil,
        selectedEdgeID: String? = nil,
        hoveredNodeID: String? = nil,
        hoveredEdgeID: String? = nil
    ) {
        self.selectedNodeID = selectedNodeID
        self.selectedEdgeID = selectedEdgeID
        self.hoveredNodeID = hoveredNodeID
        self.hoveredEdgeID = hoveredEdgeID
    }

    public func applySelectionTarget(_ target: GraphHitTarget) {
        switch target {
        case .canvas:
            selectedNodeID = nil
            selectedEdgeID = nil
        case .node(let nodeID):
            selectedNodeID = nodeID
        case .edge(let edgeID):
            selectedEdgeID = edgeID
        }
    }

    public func applyHoverTarget(_ target: GraphHitTarget) {
        switch target {
        case .canvas:
            hoveredNodeID = nil
            hoveredEdgeID = nil
        case .node(let nodeID):
            hoveredNodeID = nodeID
        case .edge(let edgeID):
            hoveredEdgeID = edgeID
        }
    }
}
