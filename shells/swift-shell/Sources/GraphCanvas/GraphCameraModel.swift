import AppKit
import Observation

@Observable
public final class GraphCameraModel {
    public var zoom: CGFloat
    public var offset: CGPoint

    public init(zoom: CGFloat = 1.0, offset: CGPoint = CGPoint(x: 48, y: 48)) {
        self.zoom = zoom
        self.offset = offset
    }
}
