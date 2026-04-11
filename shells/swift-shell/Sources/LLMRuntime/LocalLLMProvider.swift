import FetchRuntime
import Foundation

public final class LocalLLMProvider: LLMProvider {
    public let id: String
    public let displayName: String

    private let wrappedProvider: OpenAICompatibleProvider

    public init(
        id: String = "provider.local-llm",
        displayName: String = "Local LLM",
        fetchClient: any FetchClient,
        endpoint: URL
    ) {
        self.id = id
        self.displayName = displayName
        self.wrappedProvider = OpenAICompatibleProvider(
            id: id,
            displayName: displayName,
            fetchClient: fetchClient,
            configuration: OpenAIProviderConfiguration(baseURL: endpoint)
        )
    }

    public func send(_ request: LLMRequest, toolBridge: ToolCallBridge?) async throws -> LLMResponse {
        try await wrappedProvider.send(request, toolBridge: toolBridge)
    }

    public func stream(_ request: LLMRequest, toolBridge: ToolCallBridge?) -> LLMStreaming {
        wrappedProvider.stream(request, toolBridge: toolBridge)
    }
}
