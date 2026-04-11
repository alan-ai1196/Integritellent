import Observation

@Observable
public final class GraphSelectionModel {
    public var selectedNodeID: String?
    public var hoveredNodeID: String?

    public init(selectedNodeID: String? = nil, hoveredNodeID: String? = nil) {
        self.selectedNodeID = selectedNodeID
        self.hoveredNodeID = hoveredNodeID
    }
}
