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
    case bridgeBackedSubset
    case previewFallback
    case previewOnly
    case shellOwnedBoundary

    public var title: String {
        switch self {
        case .bridgeBacked:
            return "Bridge-backed"
        case .bridgeBackedSubset:
            return "Bridge-backed subset"
        case .previewFallback:
            return "Preview fallback"
        case .previewOnly:
            return "Preview-only"
        case .shellOwnedBoundary:
            return "Shell-owned boundary"
        }
    }

    public var systemImage: String {
        switch self {
        case .bridgeBacked:
            return "checkmark.seal"
        case .bridgeBackedSubset:
            return "checkmark.seal.trianglebadge.exclamationmark"
        case .previewFallback:
            return "arrow.triangle.branch"
        case .previewOnly:
            return "eye.trianglebadge.exclamationmark"
        case .shellOwnedBoundary:
            return "exclamationmark.bubble"
        }
    }

    public var countsAsBridgeBacked: Bool {
        self == .bridgeBacked || self == .bridgeBackedSubset
    }

    public var countsAsPreviewFallback: Bool {
        self == .bridgeBackedSubset || self == .previewFallback || self == .shellOwnedBoundary
    }

    public var countsAsPreviewOnly: Bool {
        self == .previewOnly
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

public enum BridgeDiagnosticsCoverageSource: String, Sendable, Hashable, Codable {
    case hostReported
    case transportFallback
    case previewOnly
}

public struct BridgeDiagnosticsDescriptor: Sendable, Hashable, Codable {
    public var mode: BridgeTransportMode
    public var boundaryDescriptor: KernelBridgeBoundaryDescriptor
    public var hostBinaryPath: String?
    public var supportedOperations: [BridgeOperationDescriptor]
    public var coverageSource: BridgeDiagnosticsCoverageSource
    public var coverageSummary: String

    public init(
        mode: BridgeTransportMode,
        boundaryDescriptor: KernelBridgeBoundaryDescriptor,
        hostBinaryPath: String?,
        supportedOperations: [BridgeOperationDescriptor],
        coverageSource: BridgeDiagnosticsCoverageSource,
        coverageSummary: String
    ) {
        self.mode = mode
        self.boundaryDescriptor = boundaryDescriptor
        self.hostBinaryPath = hostBinaryPath
        self.supportedOperations = supportedOperations
        self.coverageSource = coverageSource
        self.coverageSummary = coverageSummary
    }

    public var bridgeBackedOperationCount: Int {
        supportedOperations.filter { $0.support.countsAsBridgeBacked }.count
    }

    public var previewFallbackOperationCount: Int {
        supportedOperations.filter { $0.support.countsAsPreviewFallback }.count
    }

    public var previewOnlyOperationCount: Int {
        supportedOperations.filter { $0.support.countsAsPreviewOnly }.count
    }

    public var previewStatusSummary: String {
        switch mode {
        case .subprocessHostWithPreviewFallback:
            if previewFallbackOperationCount == 0 {
                return "No preview fallback operations are currently reported."
            }
            return "Preview transport remains non-authoritative and is only used for \(previewFallbackOperationCount) unsupported or shell-owned boundary path(s)."
        case .previewOnly:
            return "Preview-only mode is active. All listed operations are non-authoritative."
        }
    }

    public static func subprocessHost(
        hostURL: URL,
        boundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor {
        let fallback = staticSubprocessHost(hostURL: hostURL, boundaryDescriptor: boundaryDescriptor)

        do {
            let response = try ProcessBackedKernelTransport.runHost(
                BridgeHostRequest(
                    operation: "describe-bridge-support",
                    workspaceID: nil,
                    dbPath: nil,
                    params: nil
                ),
                hostURL: hostURL,
                encoder: JSONEncoder(),
                decoder: JSONDecoder()
            )
            guard let payload = response.payload else {
                return fallback
            }
            return fromHostPayload(
                payload,
                hostURL: hostURL,
                fallbackBoundaryDescriptor: boundaryDescriptor
            ) ?? fallback
        } catch {
            return fallback
        }
    }

    public static func previewOnly(
        boundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor {
        BridgeDiagnosticsDescriptor(
            mode: .previewOnly,
            boundaryDescriptor: boundaryDescriptor,
            hostBinaryPath: nil,
            supportedOperations: previewOnlyOperations,
            coverageSource: .previewOnly,
            coverageSummary: "Operation coverage is preview-owned and reported from the shell because no bridge host is present."
        )
    }

    static func fromHostPayload(
        _ payload: JSONValue,
        hostURL: URL,
        fallbackBoundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor? {
        guard let object = payload.objectValue else {
            return nil
        }

        let transportKind = object["transport_kind"]?.stringValue ?? fallbackBoundaryDescriptor.transportKind
        let contractVersion = object["contract_version"]?.stringValue ?? fallbackBoundaryDescriptor.contractVersion
        let notes = object["notes"]?.stringValue ?? fallbackBoundaryDescriptor.notes
        let boundaryDescriptor = KernelBridgeBoundaryDescriptor(
            transportKind: transportKind,
            contractVersion: contractVersion,
            notes: notes
        )

        var operations = (object["operations"]?.arrayValue ?? []).compactMap(mapOperationDescriptor)

        if let worldActionSupport = object["world_action_support"]?.objectValue,
           let supportedTypes = worldActionSupport["supported_types"]?.arrayValue {
            operations.append(
                contentsOf: supportedTypes.compactMap { entry in
                    guard let actionType = entry.stringValue else {
                        return nil
                    }
                    return BridgeOperationDescriptor(
                        id: "world.action.\(actionType)",
                        title: actionType.replacingOccurrences(of: ".", with: " ").capitalized,
                        support: .bridgeBacked,
                        detail: "Advertised by the bridge host as part of the current supported world.action subset."
                    )
                }
            )
        }

        if let fallbackBoundaries = object["fallback_boundaries"]?.arrayValue {
            operations.append(
                contentsOf: fallbackBoundaries.compactMap { entry in
                    guard let boundary = entry.objectValue else {
                        return nil
                    }
                    let id = boundary["id"]?.stringValue ?? UUID().uuidString
                    let scope = boundary["scope"]?.stringValue ?? "Shell boundary"
                    let detail = boundary["detail"]?.stringValue ?? "Boundary remains shell-owned."
                    return BridgeOperationDescriptor(
                        id: "boundary.\(id)",
                        title: scope,
                        support: .previewFallback,
                        detail: detail
                    )
                }
            )
        }

        return BridgeDiagnosticsDescriptor(
            mode: .subprocessHostWithPreviewFallback,
            boundaryDescriptor: boundaryDescriptor,
            hostBinaryPath: hostURL.path,
            supportedOperations: operations,
            coverageSource: .hostReported,
            coverageSummary: "Operation coverage is reported by the bridge host through `describe-bridge-support` and reflects its current advertised query/template/world-action subset plus shell-owned fallback boundaries."
        )
    }

    private static func staticSubprocessHost(
        hostURL: URL,
        boundaryDescriptor: KernelBridgeBoundaryDescriptor
    ) -> BridgeDiagnosticsDescriptor {
        BridgeDiagnosticsDescriptor(
            mode: .subprocessHostWithPreviewFallback,
            boundaryDescriptor: boundaryDescriptor,
            hostBinaryPath: hostURL.path,
            supportedOperations: legacyBridgeHostOperations,
            coverageSource: .transportFallback,
            coverageSummary: "Operation coverage fell back to the shell’s composed transport view because the bridge host support report was unavailable."
        )
    }

    private static func mapOperationDescriptor(_ value: JSONValue) -> BridgeOperationDescriptor? {
        guard let object = value.objectValue else {
            return nil
        }

        return BridgeOperationDescriptor(
            id: object["id"]?.stringValue ?? UUID().uuidString,
            title: object["title"]?.stringValue ?? object["id"]?.stringValue ?? "Bridge operation",
            support: support(from: object["support"]?.stringValue),
            detail: object["detail"]?.stringValue ?? "Reported by the bridge host."
        )
    }

    private static func support(from rawValue: String?) -> BridgeOperationSupport {
        switch rawValue {
        case "bridge-backed":
            return .bridgeBacked
        case "bridge-backed-subset":
            return .bridgeBackedSubset
        case "preview-only":
            return .previewOnly
        case "shell-owned", "shell-preview-fallback":
            return .shellOwnedBoundary
        case "preview-fallback":
            return .previewFallback
        default:
            return .previewFallback
        }
    }

    private static let legacyBridgeHostOperations: [BridgeOperationDescriptor] = [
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
            support: .bridgeBackedSubset,
            detail: "Routes node.create through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.node.update",
            title: "Update selected node",
            support: .bridgeBackedSubset,
            detail: "Routes node.update through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.node.delete",
            title: "Delete selected node",
            support: .bridgeBackedSubset,
            detail: "Routes node.delete through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.create",
            title: "Create edge",
            support: .bridgeBackedSubset,
            detail: "Routes edge.create through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.update",
            title: "Update selected edge",
            support: .bridgeBackedSubset,
            detail: "Routes edge.update through world.action.apply on the shared bridge host."
        ),
        BridgeOperationDescriptor(
            id: "world.action.edge.delete",
            title: "Delete selected edge",
            support: .bridgeBackedSubset,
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
