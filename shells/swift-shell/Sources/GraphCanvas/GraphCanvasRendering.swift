import AppKit
import KernelBridge

enum GraphCanvasRendering {
    static func nodeRect(for node: NodeDescriptor, camera: GraphCameraModel) -> CGRect {
        CGRect(
            x: (node.position.x * camera.zoom) + camera.offset.x,
            y: (node.position.y * camera.zoom) + camera.offset.y,
            width: node.size.x * camera.zoom,
            height: node.size.y * camera.zoom
        )
    }

    static func nodeCenter(for node: NodeDescriptor, camera: GraphCameraModel) -> CGPoint {
        let rect = nodeRect(for: node, camera: camera)
        return CGPoint(x: rect.midX, y: rect.midY)
    }

    static func edgePath(
        from source: NodeDescriptor,
        to target: NodeDescriptor,
        camera: GraphCameraModel
    ) -> NSBezierPath {
        let path = NSBezierPath()
        let sourceCenter = nodeCenter(for: source, camera: camera)
        let targetCenter = nodeCenter(for: target, camera: camera)
        let controlOffset = max(60, abs(targetCenter.x - sourceCenter.x) * 0.35)
        path.move(to: sourceCenter)
        path.curve(
            to: targetCenter,
            controlPoint1: CGPoint(x: sourceCenter.x + controlOffset, y: sourceCenter.y),
            controlPoint2: CGPoint(x: targetCenter.x - controlOffset, y: targetCenter.y)
        )
        return path
    }

    static func distanceFromPoint(_ point: CGPoint, toSegmentFrom start: CGPoint, to end: CGPoint) -> CGFloat {
        let deltaX = end.x - start.x
        let deltaY = end.y - start.y
        let squaredLength = (deltaX * deltaX) + (deltaY * deltaY)

        guard squaredLength > .leastNonzeroMagnitude else {
            return hypot(point.x - start.x, point.y - start.y)
        }

        let projection = ((point.x - start.x) * deltaX + (point.y - start.y) * deltaY) / squaredLength
        let clamped = max(0, min(1, projection))
        let nearest = CGPoint(
            x: start.x + (clamped * deltaX),
            y: start.y + (clamped * deltaY)
        )
        return hypot(point.x - nearest.x, point.y - nearest.y)
    }

    static func distanceFromPoint(_ point: CGPoint, to path: NSBezierPath) -> CGFloat {
        let flattenedPath = path.flattened
        var nearestDistance = CGFloat.greatestFiniteMagnitude
        var previousPoint: CGPoint?

        for elementIndex in 0..<flattenedPath.elementCount {
            var associatedPoints = [NSPoint](repeating: .zero, count: 3)
            let element = flattenedPath.element(at: elementIndex, associatedPoints: &associatedPoints)

            switch element {
            case .moveTo:
                previousPoint = associatedPoints[0]
            case .lineTo:
                guard let currentStart = previousPoint else {
                    previousPoint = associatedPoints[0]
                    continue
                }

                nearestDistance = min(
                    nearestDistance,
                    distanceFromPoint(point, toSegmentFrom: currentStart, to: associatedPoints[0])
                )
                previousPoint = associatedPoints[0]
            case .closePath:
                previousPoint = nil
            case .curveTo:
                continue
            case .cubicCurveTo:
                continue
            case .quadraticCurveTo:
                continue
            @unknown default:
                continue
            }
        }

        return nearestDistance
    }
}
