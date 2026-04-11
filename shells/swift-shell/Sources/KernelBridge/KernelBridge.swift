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
}
