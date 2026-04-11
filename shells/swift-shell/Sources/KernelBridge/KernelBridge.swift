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
    func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot
    func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult
    func subscribe(to subscription: KernelEventSubscription) -> KernelEventStream
    func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor]
}

public actor ShellKernelBridgeClient: ShellKernelBridge {
    private let transport: any FlatKernelBridgeTransport

    public init(transport: any FlatKernelBridgeTransport) {
        self.transport = transport
    }

    public func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot {
        try await transport.queryWorkspaceGraph(workspaceID: workspaceID)
    }

    public func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor] {
        try await transport.lookupCapabilities(ids: ids)
    }

    public func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult {
        try await transport.dispatch(command: command)
    }

    public func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream {
        transport.subscribe(to: subscription)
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
