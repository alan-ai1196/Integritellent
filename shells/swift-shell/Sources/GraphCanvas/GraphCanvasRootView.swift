import AppKit
import KernelBridge
import SwiftUI

public struct GraphCanvasRootView: NSViewRepresentable {
    public var workspace: WorkspaceGraphSnapshot
    public var camera: GraphCameraModel
    public var selection: GraphSelectionModel
    public var inputState: GraphCanvasInputState
    public var onSelectionChanged: @MainActor (String?) -> Void

    public init(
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
    }

    public func makeNSView(context: Context) -> GraphCanvasNSView {
        let view = GraphCanvasNSView()
        view.updateScene(
            workspace: workspace,
            camera: camera,
            selection: selection,
            inputState: inputState,
            onSelectionChanged: onSelectionChanged
        )
        return view
    }

    public func updateNSView(_ nsView: GraphCanvasNSView, context: Context) {
        nsView.updateScene(
            workspace: workspace,
            camera: camera,
            selection: selection,
            inputState: inputState,
            onSelectionChanged: onSelectionChanged
        )
    }
}
