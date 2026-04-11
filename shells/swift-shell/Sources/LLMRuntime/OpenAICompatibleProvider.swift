import FetchRuntime
import Foundation
import KernelBridge

public struct OpenAIProviderConfiguration: Sendable, Hashable {
    public var baseURL: URL
    public var apiKey: String?
    public var defaultHeaders: [String: String]

    public init(baseURL: URL, apiKey: String? = nil, defaultHeaders: [String: String] = [:]) {
        self.baseURL = baseURL
        self.apiKey = apiKey
        self.defaultHeaders = defaultHeaders
    }
}

public enum LLMRuntimeError: Error, LocalizedError {
    case invalidResponse(String)

    public var errorDescription: String? {
        switch self {
        case .invalidResponse(let message):
            return message
        }
    }
}

public final class OpenAICompatibleProvider: LLMProvider {
    public let id: String
    public let displayName: String

    private let fetchClient: any FetchClient
    private let configuration: OpenAIProviderConfiguration

    public init(
        id: String = "provider.openai-compatible",
        displayName: String = "OpenAI-Compatible",
        fetchClient: any FetchClient,
        configuration: OpenAIProviderConfiguration
    ) {
        self.id = id
        self.displayName = displayName
        self.fetchClient = fetchClient
        self.configuration = configuration
    }

    public func send(_ request: LLMRequest, toolBridge: ToolCallBridge?) async throws -> LLMResponse {
        let payload = try JSONEncoder().encode(OpenAIChatRequest(runtimeRequest: request, stream: false))
        let response = try await fetchClient.perform(makeFetchRequest(body: payload), policy: .init(capabilityID: "cap.llm.invoke"))
        let decoded = try JSONDecoder().decode(OpenAIChatResponse.self, from: response.body)

        guard let choice = decoded.choices.first else {
            throw LLMRuntimeError.invalidResponse("OpenAI-compatible provider returned no choices.")
        }

        return LLMResponse(
            message: LLMMessage(role: .assistant, content: choice.message.content ?? ""),
            toolCalls: choice.message.toolCalls.map { toolCall in
                LLMToolCall(
                    id: toolCall.id,
                    name: toolCall.function.name,
                    arguments: toolCall.function.arguments.jsonObject
                )
            },
            providerID: id,
            rawText: response.bodyText ?? ""
        )
    }

    public func stream(_ request: LLMRequest, toolBridge: ToolCallBridge?) -> LLMStreaming {
        let streamTask = Task(priority: .userInitiated) {
            try await self.makeStreamingEvents(for: request)
        }

        let stream = AsyncThrowingStream<LLMStreamEvent, Error> { continuation in
            Task(priority: .userInitiated) {
                do {
                    continuation.yield(.started(providerID: self.id))
                    let eventStream = try await streamTask.value
                    for try await event in eventStream {
                        continuation.yield(event)
                    }
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }
        }

        return LLMStreaming(
            stream: stream,
            cancel: {
                streamTask.cancel()
            }
        )
    }

    private func makeFetchRequest(body: Data) -> FetchRequest {
        var headers = configuration.defaultHeaders
        headers["Content-Type"] = "application/json"
        if let apiKey = configuration.apiKey, !apiKey.isEmpty {
            headers["Authorization"] = "Bearer \(apiKey)"
        }

        return FetchRequest(
            url: configuration.baseURL.appending(path: "chat/completions"),
            method: .post,
            headers: headers,
            body: body
        )
    }

    private func makeStreamingEvents(for request: LLMRequest) async throws -> AsyncThrowingStream<LLMStreamEvent, Error> {
        let payload = try JSONEncoder().encode(OpenAIChatRequest(runtimeRequest: request, stream: true))
        let fetchStream = fetchClient.stream(makeFetchRequest(body: payload), policy: .init(capabilityID: "cap.llm.invoke"))

        return AsyncThrowingStream { continuation in
            let producer = Task(priority: .userInitiated) {
                var pendingData = Data()
                var accumulatedText = ""
                var toolCalls: [LLMToolCall] = []

                do {
                    for try await event in fetchStream {
                        switch event {
                        case .responseHead:
                            break
                        case .chunk(let data):
                            pendingData.append(data)
                            let fragments = pendingData.sseFragments()
                            pendingData = fragments.remainder

                            for line in fragments.fragments {
                                guard line != "[DONE]" else { continue }
                                let decoded = try JSONDecoder().decode(OpenAIChatStreamChunk.self, from: Data(line.utf8))
                                for choice in decoded.choices {
                                    if let deltaText = choice.delta.content {
                                        accumulatedText += deltaText
                                        continuation.yield(.textDelta(deltaText))
                                    }
                                    for toolCall in choice.delta.toolCalls {
                                        let bridgedCall = LLMToolCall(
                                            id: toolCall.id ?? UUID().uuidString,
                                            name: toolCall.function.name ?? "tool.call",
                                            arguments: toolCall.function.arguments?.jsonObject ?? [:]
                                        )
                                        toolCalls.append(bridgedCall)
                                        continuation.yield(.toolCall(bridgedCall))
                                    }
                                }
                            }
                        case .completed:
                            let response = LLMResponse(
                                message: LLMMessage(role: .assistant, content: accumulatedText),
                                toolCalls: toolCalls,
                                providerID: id,
                                rawText: accumulatedText
                            )
                            continuation.yield(.completed(response))
                            continuation.finish()
                        }
                    }
                } catch {
                    continuation.finish(throwing: error)
                }
            }

            continuation.onTermination = { @Sendable _ in
                fetchStream.cancel()
                producer.cancel()
            }
        }
    }
}

private struct OpenAIChatRequest: Codable {
    struct Message: Codable {
        var role: String
        var content: String
    }

    struct Tool: Codable {
        struct Function: Codable {
            var name: String
            var description: String
        }

        var type: String
        var function: Function
    }

    var model: String
    var messages: [Message]
    var tools: [Tool]
    var stream: Bool

    init(runtimeRequest: LLMRequest, stream: Bool) {
        self.model = runtimeRequest.model
        self.messages = runtimeRequest.messages.map { Message(role: $0.role.rawValue, content: $0.content) }
        self.tools = runtimeRequest.tools.map {
            Tool(type: "function", function: .init(name: $0.name, description: $0.summary))
        }
        self.stream = stream
    }
}

private struct OpenAIChatResponse: Codable {
    struct Choice: Codable {
        struct Message: Codable {
            struct ToolCall: Codable {
                struct Function: Codable {
                    var name: String
                    var arguments: String
                }

                var id: String
                var function: Function
            }

            var content: String?
            var toolCalls: [ToolCall]

            enum CodingKeys: String, CodingKey {
                case content
                case toolCalls = "tool_calls"
            }
        }

        var message: Message
    }

    var choices: [Choice]
}

private struct OpenAIChatStreamChunk: Codable {
    struct Choice: Codable {
        struct Delta: Codable {
            struct ToolCall: Codable {
                struct Function: Codable {
                    var name: String?
                    var arguments: String?
                }

                var id: String?
                var function: Function
            }

            var content: String?
            var toolCalls: [ToolCall]

            enum CodingKeys: String, CodingKey {
                case content
                case toolCalls = "tool_calls"
            }
        }

        var delta: Delta
    }

    var choices: [Choice]
}

private extension String {
    var jsonObject: [String: JSONValue] {
        guard let data = data(using: .utf8),
              let object = try? JSONDecoder().decode([String: JSONValue].self, from: data) else {
            return [:]
        }
        return object
    }
}

private extension Data {
    func sseFragments() -> (fragments: [String], remainder: Data) {
        guard let text = String(data: self, encoding: .utf8) else {
            return ([], self)
        }

        let parts = text.components(separatedBy: "\n\n")
        let completeParts = parts.dropLast().compactMap { part -> String? in
            let trimmed = part
                .split(separator: "\n")
                .compactMap { line -> String? in
                    guard line.hasPrefix("data: ") else { return nil }
                    return String(line.dropFirst(6))
                }
                .joined()

            return trimmed.isEmpty ? nil : trimmed
        }

        let remainderText = parts.last ?? ""
        return (Array(completeParts), Data(remainderText.utf8))
    }
}
