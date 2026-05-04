public enum GraphCanvasKeyboardCommand {
    public static func deleteTarget(from selection: GraphSelectionModel) -> GraphHitTarget? {
        if let selectedNodeID = selection.selectedNodeID {
            return .node(selectedNodeID)
        }

        if let selectedEdgeID = selection.selectedEdgeID {
            return .edge(selectedEdgeID)
        }

        return nil
    }
}
