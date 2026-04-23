import Foundation

public struct GraphPoint: Sendable, Hashable, Codable {
    public var x: Double
    public var y: Double

    public init(x: Double, y: Double) {
        self.x = x
        self.y = y
    }
}

public struct NodeDescriptor: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var title: String
    public var kind: String
    public var url: String?
    public var note: String?
    public var color: String?
    public var position: GraphPoint
    public var size: GraphPoint
    public var capabilityIDs: [String]

    public init(
        id: String,
        title: String,
        kind: String,
        url: String? = nil,
        note: String? = nil,
        color: String? = nil,
        position: GraphPoint,
        size: GraphPoint = GraphPoint(x: 180, y: 88),
        capabilityIDs: [String] = []
    ) {
        self.id = id
        self.title = title
        self.kind = kind
        self.url = url
        self.note = note
        self.color = color
        self.position = position
        self.size = size
        self.capabilityIDs = capabilityIDs
    }
}

public struct EdgeDescriptor: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var fromNodeID: String
    public var toNodeID: String
    public var kind: String
    public var label: String
    public var sourceURL: String?
    public var sourceAnchorText: String?
    public var weakened: Bool
    public var broken: Bool

    public init(
        id: String,
        fromNodeID: String,
        toNodeID: String,
        kind: String,
        label: String,
        sourceURL: String? = nil,
        sourceAnchorText: String? = nil,
        weakened: Bool = false,
        broken: Bool = false
    ) {
        self.id = id
        self.fromNodeID = fromNodeID
        self.toNodeID = toNodeID
        self.kind = kind
        self.label = label
        self.sourceURL = sourceURL
        self.sourceAnchorText = sourceAnchorText
        self.weakened = weakened
        self.broken = broken
    }
}

public struct CapabilityDescriptor: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var name: String
    public var kind: String
    public var summary: String

    public init(id: String, name: String, kind: String, summary: String) {
        self.id = id
        self.name = name
        self.kind = kind
        self.summary = summary
    }
}

public struct WorkspaceGraphSnapshot: Sendable, Hashable, Codable {
    public var workspaceID: String
    public var workspaceTitle: String
    public var nodes: [NodeDescriptor]
    public var edges: [EdgeDescriptor]
    public var lastUpdatedAt: Date

    public init(
        workspaceID: String,
        workspaceTitle: String,
        nodes: [NodeDescriptor],
        edges: [EdgeDescriptor],
        lastUpdatedAt: Date = .now
    ) {
        self.workspaceID = workspaceID
        self.workspaceTitle = workspaceTitle
        self.nodes = nodes
        self.edges = edges
        self.lastUpdatedAt = lastUpdatedAt
    }
}

public enum KernelEnvelopeKind: String, Sendable, Hashable, Codable {
    case command
    case query
    case event
}

public struct KernelEnvelopeSource: Sendable, Hashable, Codable {
    public var kind: String
    public var id: String

    public init(kind: String, id: String) {
        self.kind = kind
        self.id = id
    }
}

public struct KernelEnvelopeActor: Sendable, Hashable, Codable {
    public var actorType: String
    public var actorID: String

    public init(actorType: String, actorID: String) {
        self.actorType = actorType
        self.actorID = actorID
    }
}

public struct KernelEnvelope: Sendable, Hashable, Codable, Identifiable {
    public var id: String { messageID }
    public var kind: KernelEnvelopeKind
    public var messageID: String
    public var messageName: String
    public var timestamp: Date
    public var source: KernelEnvelopeSource
    public var actor: KernelEnvelopeActor
    public var context: [String: JSONValue]
    public var target: [String: JSONValue]
    public var payload: [String: JSONValue]
    public var meta: [String: JSONValue]
    public var correlationID: String?
    public var causationID: String?

    public init(
        kind: KernelEnvelopeKind,
        messageID: String = UUID().uuidString,
        messageName: String,
        timestamp: Date = .now,
        source: KernelEnvelopeSource,
        actor: KernelEnvelopeActor,
        context: [String: JSONValue] = [:],
        target: [String: JSONValue] = [:],
        payload: [String: JSONValue] = [:],
        meta: [String: JSONValue] = [:],
        correlationID: String? = nil,
        causationID: String? = nil
    ) {
        self.kind = kind
        self.messageID = messageID
        self.messageName = messageName
        self.timestamp = timestamp
        self.source = source
        self.actor = actor
        self.context = context
        self.target = target
        self.payload = payload
        self.meta = meta
        self.correlationID = correlationID
        self.causationID = causationID
    }
}

public struct KernelDispatchResult: Sendable, Hashable, Codable {
    public var accepted: Bool
    public var message: String
    public var emittedEvents: [KernelEnvelope]

    public init(accepted: Bool, message: String, emittedEvents: [KernelEnvelope] = []) {
        self.accepted = accepted
        self.message = message
        self.emittedEvents = emittedEvents
    }
}

public struct KernelEventSubscription: Sendable, Hashable, Codable {
    public var streamName: String
    public var workspaceID: String?
    public var filters: [String: JSONValue]

    public init(streamName: String, workspaceID: String? = nil, filters: [String: JSONValue] = [:]) {
        self.streamName = streamName
        self.workspaceID = workspaceID
        self.filters = filters
    }
}

public extension WorkspaceGraphSnapshot {
    static let bootstrap = WorkspaceGraphSnapshot(
        workspaceID: "workspace.bootstrap",
        workspaceTitle: "Swift Shell Bootstrap Workspace",
        nodes: [
            NodeDescriptor(
                id: "node.workflow.fetch",
                title: "Fetch Capability",
                kind: "capability.fetch",
                position: GraphPoint(x: 140, y: 120),
                capabilityIDs: ["cap.fetch"]
            ),
            NodeDescriptor(
                id: "node.workflow.graph",
                title: "Graph Canvas",
                kind: "workspace.graph",
                position: GraphPoint(x: 420, y: 260),
                capabilityIDs: ["cap.graph.render"]
            ),
            NodeDescriptor(
                id: "node.workflow.llm",
                title: "External LLM",
                kind: "capability.llm",
                position: GraphPoint(x: 720, y: 120),
                capabilityIDs: ["cap.llm.invoke"]
            ),
        ],
        edges: [
            EdgeDescriptor(
                id: "edge.bootstrap.1",
                fromNodeID: "node.workflow.fetch",
                toNodeID: "node.workflow.graph",
                kind: "workflow.input",
                label: "hydrates"
            ),
            EdgeDescriptor(
                id: "edge.bootstrap.2",
                fromNodeID: "node.workflow.graph",
                toNodeID: "node.workflow.llm",
                kind: "workflow.invoke",
                label: "dispatches"
            ),
        ]
    )
}
