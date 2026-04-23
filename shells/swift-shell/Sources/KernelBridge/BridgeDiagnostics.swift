import Foundation

public enum BridgeTransportMode: String, Sendable, Hashable, Codable {
    case subprocessHostWithPreviewFallback
    case previewOnly

    public var title: String {
        switch self {
        case .subprocessHostWithPreviewFallback:
            return "Subprocess bridge host"
        case .previewOnly:
            return "Preview-only transport"
        }
    }

    public var summary: String {
        switch self {
        case .subprocessHostWithPreviewFallback:
            return "Shared queries, supported world actions, and event polling use the explicit bridge host. Preview remains a non-authoritative fallback for unsupported paths."
        case .previewOnly:
            return "No bridge host is active. All exposed bridge paths are running through the non-authoritative preview transport."
        }
    }
}

public enum BridgeOperationSupport: String, Sendable, Hashable, Codable {
    case bridgeBacked
    case previewFallback
    case previewOnly

    public var title: String {
        switch self {
        case .bridgeBacked:
            return "Bridge-backed"
        case .previewFallback:
            return "Preview fallback"
        case .previewOnly:
            return "Preview-only"
        }
    }

    public var systemImage: String {
        switch self {
        case .bridgeBacked:
            return "checkmark.seal"
        case .previewFallback:
            return "arrow.triangle.branch"
        case .previewOnly:
            return "eye.trianglebadge.exclamationmark"
        }
    }
}

public struct BridgeOperationDescriptor: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var title: String
    public var support: BridgeOperationSupport
    public var detail: String

    public init(id: String, title: String, support: BridgeOperationSupport, detail: String) {
        self.id = id
        self.title = title
        self.support = support
        self.detail = detail
    }
}

public struct BridgeDiagnosticsDescriptor: Sendable, Hashable, Codable {
    public var mode: BridgeTransportMode
    public var boundaryDescriptor: KernelBridgeBoundaryDescriptor
    public var hostBinaryPath: String?
    public var supportedOperations: [BridgeOperationDescriptor]

    public init(
        mode: BridgeTransportMode,
        boundaryDescriptor: KernelBridgeBoundaryDescriptor,
        hostBinaryPath: String?,
        supportedOperations: [BridgeOperationDescriptor]
    ) {
        self.mode = mode
        self.boundaryDescriptor = boundaryDescriptor
        self.hostBinaryPath = hostBinaryPath
        self.supportedOperations = supportedOperations
    }

    public var bridgeBackedOperationCount: Int {
        supportedOperations.filter { $0.support == .bridgeBacked }.count
    }

    public var previewFallbackOperationCount: Int {
        supportedOperations.filter { $0.support == .previewFallback }.count
    }

    public var previewOnlyOperationCount: Int {
        supportedOperations.filter { $0.support == .previewOnly }.count
    }

    public var previewStatusSummary: String {
        switch mode {
        case .subprocessHostWithPreviewFallback:
            if previewFallbackOperationCount == 0 {
                return "No preview fallback operations are currently advertised."
            }
            return "Preview transport remains non-authoritative and is only used for \(previewFallbackOperationCount) unsupported path(s)."
        case .previewOnly:
            return "Preview-only mode is active. All listed operations are non-authoritative."
        }
    }

    public var coverageSummary: String {
        "Operation coverage is derived from the composed Swift-shell transport contract and is not a dynamic bridge-host capability probe."
    }

    public static func subprocessHost(
        hostURL: URL,
        boundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor {
        BridgeDiagnosticsDescriptor(
            mode: .subprocessHostWithPreviewFallback,
            boundaryDescriptor: boundaryDescriptor,
            hostBinaryPath: hostURL.path,
            supportedOperations: bridgeHostOperations
        )
    }

    public static func previewOnly(
        boundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor {
        BridgeDiagnosticsDescriptor(
            mode: .previewOnly,
            boundaryDescriptor: boundaryDescriptor,
            hostBinaryPath: nil,
            supportedOperations: previewOnlyOperations
        )
    }

    private static let bridgeHostOperations: [BridgeOperationDescriptor] = [
        BridgeOperationDescriptor(
            id: "workspace.query",
            title: "Query workspace graph",
            support: .bridgeBacked,
            detail: "Uses the bridge host query-world-state path against shared world state."
        ),
        BridgeOperationDescriptor(
            id: "workspace.bootstrap",
            title: "Bootstrap workspace",
            support: .bridgeBacked,
            detail: "Uses the bridge host ensure-bootstrap-workspace path when no workspace exists."
        ),
        BridgeOperationDescriptor(
            id: "capabilities.list",
            title: "List capabilities",
            support: .bridgeBacked,
            detail: "Uses the bridge host capability registry listing path."
        ),
        BridgeOperationDescriptor(
            id: "events.poll",
            title: "Poll event stream",
            support: .bridgeBacked,
            detail: "Uses the bridge host poll-event-stream path for shared world and agent events."
        ),
        BridgeOperationDescriptor(
            id: "templates.list",
            title: "List template registry",
            support: .bridgeBacked,
            detail: "Uses the bridge host list-template-registry path."
        ),
        BridgeOperationDescriptor(
            id: "templates.export",
            title: "Export template projection",
            support: .bridgeBacked,
            detail: "Uses the bridge host export-template-safe path."
        ),
        BridgeOperationDescriptor(
            id: "templates.import",
            title: "Import template projection",
            support: .bridgeBacked,
            detail: "Uses the bridge host import-template-safe path."
        ),
        BridgeOperationDescriptor(
            id: "world.action.node.create",
            title: "Create node",
            support: .bridgeBacked,
            detail: "Routes node.create through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.node.update",
            title: "Update selected node",
            support: .bridgeBacked,
            detail: "Routes node.update through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.node.delete",
            title: "Delete selected node",
            support: .bridgeBacked,
            detail: "Routes node.delete through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.create",
            title: "Create edge",
            support: .bridgeBacked,
            detail: "Routes edge.create through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.update",
            title: "Update selected edge",
            support: .bridgeBacked,
            detail: "Routes edge.update through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.delete",
            title: "Delete selected edge",
            support: .bridgeBacked,
            detail: "Routes edge.delete through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "command.unsupported",
            title: "Unsupported command dispatch",
            support: .previewFallback,
            detail: "Commands outside the supported bridge-host world.action path still fall back to preview transport."
        ),
    ]

    private static let previewOnlyOperations: [BridgeOperationDescriptor] = [
        BridgeOperationDescriptor(
            id: "workspace.query",
            title: "Query workspace graph",
            support: .previewOnly,
            detail: "Preview transport returns scaffold workspace state only."
        ),
        BridgeOperationDescriptor(
            id: "capabilities.list",
            title: "List capabilities",
            support: .previewOnly,
            detail: "Preview transport returns scaffold capability descriptors only."
        ),
        BridgeOperationDescriptor(
            id: "templates.list",
            title: "List template registry",
            support: .previewOnly,
            detail: "Preview transport returns scaffold template registry entries only."
        ),
        BridgeOperationDescriptor(
            id: "templates.export",
            title: "Export template projection",
            support: .previewOnly,
            detail: "Preview transport returns scaffold export metadata only."
        ),
        BridgeOperationDescriptor(
            id: "templates.import",
            title: "Import template projection",
            support: .previewOnly,
            detail: "Preview transport returns scaffold import metadata only."
        ),
        BridgeOperationDescriptor(
            id: "events.subscribe",
            title: "Subscribe to bridge events",
            support: .previewOnly,
            detail: "Preview transport emits scaffold event envelopes only."
        ),
        BridgeOperationDescriptor(
            id: "world.action.dispatch",
            title: "Dispatch world actions",
            support: .previewOnly,
            detail: "Preview transport can acknowledge commands, but it is not shared world truth."
        ),
    ]
}
