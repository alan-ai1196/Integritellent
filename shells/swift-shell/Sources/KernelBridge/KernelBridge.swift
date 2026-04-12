import Foundation

public struct KernelEventStream: AsyncSequence, Sendable {
    public typealias Element = KernelEnvelope

    private let baseStream: AsyncStream<KernelEnvelope>

    public init(_ build: @escaping @Sendable (AsyncStream<KernelEnvelope>.Continuation) -> Void) {
        self.baseStream = AsyncStream { continuation in
            build(continuation)
        }
    }

    public init(stream: AsyncStream<KernelEnvelope>) {
        self.baseStream = stream
    }

    public func makeAsyncIterator() -> AsyncStream<KernelEnvelope>.AsyncIterator {
        baseStream.makeAsyncIterator()
    }
}

public protocol KernelQueryHandling: Sendable {
    func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot
    func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor]
    func queryTemplateRegistry(_ query: TemplateRegistryQuery?) async throws -> TemplateRegistryCatalog
    func exportTemplate(_ request: TemplateExportRequest) async throws -> TemplateExportOperationResult
    func importTemplate(_ request: TemplateImportRequest) async throws -> TemplateImportOperationResult
}

public protocol KernelCommandDispatching: Sendable {
    func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult
}

public protocol KernelEventSubscribing: Sendable {
    func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream
}

public typealias ShellKernelBridge = KernelQueryHandling & KernelCommandDispatching & KernelEventSubscribing

public protocol FlatKernelBridgeTransport: Sendable {
    var boundaryDescriptor: KernelBridgeBoundaryDescriptor { get }

    func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot
    func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult
    func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream
    func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor]
    func queryTemplateRegistry(_ query: TemplateRegistryQuery?) async throws -> TemplateRegistryCatalog
    func exportTemplate(_ request: TemplateExportRequest) async throws -> TemplateExportOperationResult
    func importTemplate(_ request: TemplateImportRequest) async throws -> TemplateImportOperationResult
}

public actor ShellKernelBridgeClient: ShellKernelBridge {
    private let transport: any FlatKernelBridgeTransport
    private let codec: KernelBridgeCodec

    public init(transport: any FlatKernelBridgeTransport, codec: KernelBridgeCodec = KernelBridgeCodec()) {
        self.transport = transport
        self.codec = codec
    }

    public func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot {
        try await transport.queryWorkspaceGraph(workspaceID: workspaceID)
    }

    public func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor] {
        try await transport.lookupCapabilities(ids: ids)
    }

    public func queryTemplateRegistry(_ query: TemplateRegistryQuery? = nil) async throws -> TemplateRegistryCatalog {
        try await transport.queryTemplateRegistry(query)
    }

    public func exportTemplate(_ request: TemplateExportRequest) async throws -> TemplateExportOperationResult {
        try await transport.exportTemplate(request)
    }

    public func importTemplate(_ request: TemplateImportRequest) async throws -> TemplateImportOperationResult {
        try await transport.importTemplate(request)
    }

    public func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult {
        _ = try codec.encodeEnvelope(command)
        return try await transport.dispatch(command: command)
    }

    public func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream {
        await transport.subscribe(to: subscription)
    }

    public func boundaryDescriptor() -> KernelBridgeBoundaryDescriptor {
        transport.boundaryDescriptor
    }
}

public extension KernelEnvelope {
    static func graphSelectionCommand(workspaceID: String, nodeID: String?) -> KernelEnvelope {
        KernelEnvelope(
            kind: .command,
            messageName: "node.selection.set",
            source: KernelEnvelopeSource(kind: "shell", id: "swift-shell"),
            actor: KernelEnvelopeActor(actorType: "local_user", actorID: "swift-shell-bootstrap"),
            context: [
                "workspace_id": .string(workspaceID),
                "surface": .string("graph.canvas"),
            ],
            target: [
                "node_id": nodeID.map(JSONValue.string) ?? .null,
            ],
            payload: [
                "selected_node_id": nodeID.map(JSONValue.string) ?? .null,
            ],
            meta: [
                "bridge_mode": .string("flat-contract-preview"),
            ]
        )
    }

    static func worldAction(_ action: [String: JSONValue], actorID: String = "swift-shell-bootstrap") -> KernelEnvelope {
        let workspaceID = action["workspace_id"]?.stringValue
        let correlationID = action["correlation_id"]?.stringValue

        return KernelEnvelope(
            kind: .command,
            messageName: "world.action.apply",
            source: KernelEnvelopeSource(kind: "shell", id: "swift-shell"),
            actor: KernelEnvelopeActor(actorType: "local_user", actorID: actorID),
            context: [
                "workspace_id": workspaceID.map(JSONValue.string) ?? .null,
                "surface": .string("swift-shell"),
            ],
            target: [
                "entity_type": action["type"]?.stringValue?.split(separator: ".").first.map { .string(String($0)) } ?? .null,
            ],
            payload: [
                "action": .object(action),
            ],
            meta: [
                "bridge_mode": .string("flat-contract-world-action"),
            ],
            correlationID: correlationID
        )
    }
}
