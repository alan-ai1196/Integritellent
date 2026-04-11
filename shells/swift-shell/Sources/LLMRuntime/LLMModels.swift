import Foundation
import KernelBridge

public enum LLMRole: String, Sendable, Hashable, Codable {
    case system
    case user
    case assistant
    case tool
}

public struct LLMMessage: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var role: LLMRole
    public var content: String

    public init(id: String = UUID().uuidString, role: LLMRole, content: String) {
        self.id = id
        self.role = role
        self.content = content
    }
}

public struct LLMToolDefinition: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var name: String
    public var summary: String

    public init(id: String, name: String, summary: String) {
        self.id = id
        self.name = name
        self.summary = summary
    }
}

public struct LLMToolCall: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var name: String
    public var arguments: [String: JSONValue]

    public init(id: String = UUID().uuidString, name: String, arguments: [String: JSONValue]) {
        self.id = id
        self.name = name
        self.arguments = arguments
    }
}

public struct LLMRequest: Sendable, Hashable, Codable {
    public var model: String
    public var messages: [LLMMessage]
    public var tools: [LLMToolDefinition]
    public var metadata: [String: JSONValue]

    public init(
        model: String,
        messages: [LLMMessage],
        tools: [LLMToolDefinition] = [],
        metadata: [String: JSONValue] = [:]
    ) {
        self.model = model
        self.messages = messages
        self.tools = tools
        self.metadata = metadata
    }
}

public struct LLMResponse: Sendable, Hashable, Codable {
    public var message: LLMMessage
    public var toolCalls: [LLMToolCall]
    public var providerID: String
    public var rawText: String

    public init(message: LLMMessage, toolCalls: [LLMToolCall], providerID: String, rawText: String) {
        self.message = message
        self.toolCalls = toolCalls
        self.providerID = providerID
        self.rawText = rawText
    }
}

public enum LLMStreamEvent: Sendable, Hashable {
    case started(providerID: String)
    case textDelta(String)
    case toolCall(LLMToolCall)
    case completed(LLMResponse)
}

public protocol LLMProvider: Sendable {
    var id: String { get }
    var displayName: String { get }

    func send(_ request: LLMRequest, toolBridge: ToolCallBridge?) async throws -> LLMResponse
    func stream(_ request: LLMRequest, toolBridge: ToolCallBridge?) -> LLMStreaming
}

public struct ToolCallBridge: Sendable {
    public var lookupCapabilities: @Sendable ([String]) async throws -> [CapabilityDescriptor]
    public var invokeCapability: @Sendable (String, [String: JSONValue]) async throws -> KernelDispatchResult

    public init(
        lookupCapabilities: @escaping @Sendable ([String]) async throws -> [CapabilityDescriptor],
        invokeCapability: @escaping @Sendable (String, [String: JSONValue]) async throws -> KernelDispatchResult
    ) {
        self.lookupCapabilities = lookupCapabilities
        self.invokeCapability = invokeCapability
    }
}
