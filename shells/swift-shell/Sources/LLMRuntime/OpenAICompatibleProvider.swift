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
    case providerRejected(statusCode: Int, message: String, bodyText: String?)
    case malformedStreamPayload(String)

    public var errorDescription: String? {
        switch self {
        case .invalidResponse(let message):
            return message
        case .providerRejected(let statusCode, let message, _):
            return "OpenAI-compatible provider rejected the request with HTTP \(statusCode): \(message)"
        case .malformedStreamPayload(let message):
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
        try validateSuccessfulStatus(for: response)
        let decoded = try decodeChatResponse(from: response)

        guard let choice = decoded.choices.first else {
            throw LLMRuntimeError.invalidResponse("OpenAI-compatible provider returned no choices.")
        }

        let toolCalls = choice.message.toolCalls.map { toolCall in
            LLMToolCall(
                id: toolCall.id,
                name: toolCall.function.name,
                arguments: toolCall.function.arguments.jsonObject
            )
        }
        try await invokeToolCalls(toolCalls, declaredTools: request.tools, toolBridge: toolBridge)

        return LLMResponse(
            message: LLMMessage(role: .assistant, content: choice.message.content ?? ""),
            toolCalls: toolCalls,
            providerID: id,
            rawText: response.bodyText ?? ""
        )
    }

    public func stream(_ request: LLMRequest, toolBridge: ToolCallBridge?) -> LLMStreaming {
        let streamTask = Task(priority: .userInitiated) {
            try await self.makeStreamingEvents(for: request, toolBridge: toolBridge)
        }

        let stream = AsyncThrowingStream<LLMStreamEvent, Error> { continuation in
            let relayTask = Task(priority: .userInitiated) {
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

            continuation.onTermination = { @Sendable _ in
                relayTask.cancel()
                streamTask.cancel()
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
        let baseRequest = FetchRequest(
            url: configuration.baseURL.appending(path: "chat/completions"),
            method: .post,
            headers: headers,
            body: body
        )
        return FetchRequestBuilder.authorized(request: baseRequest, bearerToken: configuration.apiKey)
    }

    private func makeStreamingEvents(
        for request: LLMRequest,
        toolBridge: ToolCallBridge?
    ) async throws -> AsyncThrowingStream<LLMStreamEvent, Error> {
        let payload = try JSONEncoder().encode(OpenAIChatRequest(runtimeRequest: request, stream: true))
        let fetchStream = fetchClient.stream(makeFetchRequest(body: payload), policy: .init(capabilityID: "cap.llm.invoke"))

        return AsyncThrowingStream { continuation in
            let producer = Task(priority: .userInitiated) {
                var pendingData = Data()
                var accumulatedText = ""
                var nonSuccessHead: FetchResponseHead?
                var nonSuccessBody = Data()
                var toolCallOrder: [String] = []
                var toolCallStates: [String: StreamingToolCallState] = [:]
                var emittedToolCallKeys: Set<String> = []

                do {
                    for try await event in fetchStream {
                        switch event {
                        case .responseHead(let head):
                            if !(200..<300).contains(head.statusCode) {
                                nonSuccessHead = head
                            }
                        case .chunk(let data):
                            if nonSuccessHead != nil {
                                nonSuccessBody.append(data)
                                continue
                            }
                            pendingData.append(data)
                            let fragments = pendingData.sseFragments()
                            pendingData = fragments.remainder

                            for line in fragments.fragments {
                                guard line != "[DONE]" else { continue }
                                let decoded = try decodeStreamChunk(from: line)
                                for choice in decoded.choices {
                                    if let deltaText = choice.delta.content {
                                        accumulatedText += deltaText
                                        continuation.yield(.textDelta(deltaText))
                                    }
                                    for toolCall in choice.delta.toolCalls {
                                        let key = toolCall.streamKey
                                        if toolCallStates[key] == nil {
                                            toolCallOrder.append(key)
                                            toolCallStates[key] = StreamingToolCallState(key: key)
                                        }
                                        toolCallStates[key]?.merge(toolCall)
                                        if !emittedToolCallKeys.contains(key),
                                           let bridgedCall = toolCallStates[key]?.bridgedCallIfReady {
                                            try await invokeToolCalls(
                                                [bridgedCall],
                                                declaredTools: request.tools,
                                                toolBridge: toolBridge
                                            )
                                            emittedToolCallKeys.insert(key)
                                            continuation.yield(.toolCall(bridgedCall))
                                        }
                                    }
                                }
                            }
                        case .completed(let response):
                            if let nonSuccessHead {
                                throw makeProviderRejectedError(
                                    statusCode: nonSuccessHead.statusCode,
                                    body: nonSuccessBody.isEmpty ? response.body : nonSuccessBody
                                )
                            }

                            try validateStreamingRemainder(pendingData)

                            let toolCalls = toolCallOrder.compactMap { toolCallStates[$0]?.finalizedCall }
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

    private func validateSuccessfulStatus(for response: FetchResponse) throws {
        guard (200..<300).contains(response.head.statusCode) else {
            throw makeProviderRejectedError(statusCode: response.head.statusCode, body: response.body)
        }
    }

    private func invokeToolCalls(
        _ toolCalls: [LLMToolCall],
        declaredTools: [LLMToolDefinition],
        toolBridge: ToolCallBridge?
    ) async throws {
        guard let toolBridge else {
            return
        }

        let toolIDsByName = Dictionary(uniqueKeysWithValues: declaredTools.map { ($0.name, $0.id) })

        for toolCall in toolCalls {
            let capabilityID = toolIDsByName[toolCall.name] ?? toolCall.name
            _ = try await toolBridge.invokeCapability(capabilityID, toolCall.arguments)
        }
    }

    private func decodeChatResponse(from response: FetchResponse) throws -> OpenAIChatResponse {
        do {
            return try JSONDecoder().decode(OpenAIChatResponse.self, from: response.body)
        } catch {
            let snippet = sanitizedBodySnippet(from: response.body)
            throw LLMRuntimeError.invalidResponse(
                "OpenAI-compatible provider returned an invalid JSON response\(snippet.map { ": \($0)" } ?? ".")"
            )
        }
    }

    private func decodeStreamChunk(from line: String) throws -> OpenAIChatStreamChunk {
        do {
            return try JSONDecoder().decode(OpenAIChatStreamChunk.self, from: Data(line.utf8))
        } catch {
            throw LLMRuntimeError.malformedStreamPayload(
                "OpenAI-compatible stream emitted a malformed JSON chunk: \(sanitizedLineSnippet(line))"
            )
        }
    }

    private func validateStreamingRemainder(_ pendingData: Data) throws {
        guard !pendingData.isEmpty else {
            return
        }

        if let remainderText = String(data: pendingData, encoding: .utf8)?
            .trimmingCharacters(in: .whitespacesAndNewlines),
           !remainderText.isEmpty {
            throw LLMRuntimeError.malformedStreamPayload(
                "OpenAI-compatible stream ended with an incomplete SSE frame: \(sanitizedLineSnippet(remainderText))"
            )
        }

        throw LLMRuntimeError.malformedStreamPayload(
            "OpenAI-compatible stream ended with undecodable UTF-8 payload bytes."
        )
    }

    private func makeProviderRejectedError(statusCode: Int, body: Data) -> LLMRuntimeError {
        let bodyText = String(data: body, encoding: .utf8)
        let parsedMessage = parseErrorMessage(from: body)
            ?? bodyText?.trimmingCharacters(in: .whitespacesAndNewlines)
            ?? HTTPURLResponse.localizedString(forStatusCode: statusCode)

        return .providerRejected(
            statusCode: statusCode,
            message: parsedMessage,
            bodyText: bodyText
        )
    }

    private func parseErrorMessage(from body: Data) -> String? {
        guard let decoded = try? JSONDecoder().decode(OpenAIErrorEnvelope.self, from: body) else {
            return nil
        }

        var parts: [String] = []
        if let message = decoded.error.message?.trimmingCharacters(in: .whitespacesAndNewlines),
           !message.isEmpty {
            parts.append(message)
        }
        if let type = decoded.error.type?.trimmingCharacters(in: .whitespacesAndNewlines),
           !type.isEmpty {
            parts.append("type=\(type)")
        }
        if let code = decoded.error.code?.trimmingCharacters(in: .whitespacesAndNewlines),
           !code.isEmpty {
            parts.append("code=\(code)")
        }
        return parts.isEmpty ? nil : parts.joined(separator: " ")
    }

    private func sanitizedBodySnippet(from data: Data) -> String? {
        guard let text = String(data: data, encoding: .utf8)?
            .trimmingCharacters(in: .whitespacesAndNewlines),
              !text.isEmpty else {
            return nil
        }

        return sanitizedLineSnippet(text)
    }

    private func sanitizedLineSnippet(_ text: String) -> String {
        let collapsed = text
            .replacingOccurrences(of: "\r\n", with: " ")
            .replacingOccurrences(of: "\n", with: " ")
            .replacingOccurrences(of: "\r", with: " ")
        let trimmed = collapsed.trimmingCharacters(in: .whitespacesAndNewlines)
        if trimmed.count <= 240 {
            return trimmed
        }
        return String(trimmed.prefix(240)) + "..."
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

            init(content: String?, toolCalls: [ToolCall]) {
                self.content = content
                self.toolCalls = toolCalls
            }

            init(from decoder: Decoder) throws {
                let container = try decoder.container(keyedBy: CodingKeys.self)
                content = try container.decodeIfPresent(String.self, forKey: .content)
                toolCalls = try container.decodeIfPresent([ToolCall].self, forKey: .toolCalls) ?? []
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

                var index: Int?
                var id: String?
                var function: Function
            }

            var content: String?
            var toolCalls: [ToolCall]

            enum CodingKeys: String, CodingKey {
                case content
                case toolCalls = "tool_calls"
            }

            init(content: String?, toolCalls: [ToolCall]) {
                self.content = content
                self.toolCalls = toolCalls
            }

            init(from decoder: Decoder) throws {
                let container = try decoder.container(keyedBy: CodingKeys.self)
                content = try container.decodeIfPresent(String.self, forKey: .content)
                toolCalls = try container.decodeIfPresent([ToolCall].self, forKey: .toolCalls) ?? []
            }
        }

        var delta: Delta
    }

    var choices: [Choice]
}

private struct OpenAIErrorEnvelope: Codable {
    struct ErrorPayload: Codable {
        var message: String?
        var type: String?
        var code: String?
    }

    var error: ErrorPayload
}

private extension OpenAIChatStreamChunk.Choice.Delta.ToolCall {
    var streamKey: String {
        if let index {
            return "tool-call-\(index)"
        }
        if let id, !id.isEmpty {
            return id
        }
        return "tool-call-anonymous"
    }
}

private struct StreamingToolCallState {
    let key: String
    var id: String?
    var name: String?
    var argumentsText = ""

    mutating func merge(_ delta: OpenAIChatStreamChunk.Choice.Delta.ToolCall) {
        if let deltaID = delta.id, !deltaID.isEmpty {
            id = deltaID
        }
        if let deltaName = delta.function.name, !deltaName.isEmpty {
            name = deltaName
        }
        if let deltaArguments = delta.function.arguments, !deltaArguments.isEmpty {
            argumentsText += deltaArguments
        }
    }

    var bridgedCallIfReady: LLMToolCall? {
        guard let name else {
            return nil
        }

        guard let arguments = argumentsText.jsonObjectIfValid else {
            return nil
        }

        return LLMToolCall(id: id ?? key, name: name, arguments: arguments)
    }

    var finalizedCall: LLMToolCall? {
        guard let name else {
            return nil
        }

        return LLMToolCall(
            id: id ?? key,
            name: name,
            arguments: argumentsText.jsonObjectIfValid ?? [:]
        )
    }
}

private extension String {
    var jsonObject: [String: JSONValue] {
        guard let data = data(using: .utf8),
              let object = try? JSONDecoder().decode([String: JSONValue].self, from: data) else {
            return [:]
        }
        return object
    }

    var jsonObjectIfValid: [String: JSONValue]? {
        guard let data = data(using: .utf8) else {
            return nil
        }
        return try? JSONDecoder().decode([String: JSONValue].self, from: data)
    }
}

private extension Data {
    func sseFragments() -> (fragments: [String], remainder: Data) {
        guard let text = String(data: self, encoding: .utf8) else {
            return ([], self)
        }

        let normalizedText = text
            .replacingOccurrences(of: "\r\n", with: "\n")
            .replacingOccurrences(of: "\r", with: "\n")

        let parts = normalizedText.components(separatedBy: "\n\n")
        let completeParts = parts.dropLast().compactMap { part -> String? in
            let dataLines = part
                .split(separator: "\n", omittingEmptySubsequences: false)
                .compactMap { rawLine -> String? in
                    guard rawLine.hasPrefix("data:") else { return nil }
                    let contentStart = rawLine.index(rawLine.startIndex, offsetBy: 5)
                    let remainder = rawLine[contentStart...]
                    if remainder.first == " " {
                        return String(remainder.dropFirst())
                    }
                    return String(remainder)
                }
            let trimmed = dataLines.joined(separator: "\n")

            return trimmed.isEmpty ? nil : trimmed
        }

        let remainderText = parts.last ?? ""
        return (Array(completeParts), Data(remainderText.utf8))
    }
}
