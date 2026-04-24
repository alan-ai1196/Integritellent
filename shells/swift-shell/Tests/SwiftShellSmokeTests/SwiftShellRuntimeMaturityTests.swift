import FetchRuntime
import Foundation
import KernelBridge
import LLMRuntime
import Testing

@Test
func fetchRequestBuilderBuildsJSONRequestsWithMergedHeaders() throws {
    struct Payload: Encodable {
        var query: String
        var limit: Int
    }

    let request = try FetchRequestBuilder.jsonRequest(
        url: URL(string: "https://example.com/search")!,
        method: .post,
        headers: [
            "Accept": "application/json",
            "Content-Type": "text/plain",
        ],
        payload: Payload(query: "graph", limit: 3)
    )
    let decoded = try JSONSerialization.jsonObject(with: request.body ?? Data()) as? [String: Any]

    #expect(request.method == .post)
    #expect(request.headers["Accept"] == "application/json")
    #expect(request.headers["Content-Type"] == "application/json")
    #expect(decoded?["query"] as? String == "graph")
    #expect(decoded?["limit"] as? Int == 3)
}

@Test
func fetchRequestBuilderAuthorizationPreservesRequestWhenTokenIsMissing() {
    let request = FetchRequest(
        id: "fetch.request.auth",
        url: URL(string: "https://example.com")!,
        method: .post,
        headers: ["Accept": "application/json"],
        body: Data("{}".utf8)
    )

    #expect(FetchRequestBuilder.authorized(request: request, bearerToken: nil) == request)
    #expect(FetchRequestBuilder.authorized(request: request, bearerToken: "") == request)
}

@Test
func fetchContractProjectionBuildsSharedEnvelopeEvents() {
    let request = FetchRequest(
        id: "fetch.request.1",
        url: URL(string: "https://example.com/data.json")!,
        method: .get
    )
    let response = FetchResponse(
        head: FetchResponseHead(
            requestID: request.id,
            url: request.url,
            statusCode: 200,
            headers: ["Content-Type": "application/json"],
            mimeType: "application/json"
        ),
        body: Data(#"{"ok":true}"#.utf8)
    )
    let context = FetchProjectionContext(
        workspaceID: "workspace.fetch",
        actorID: "swift-shell-test",
        sourceID: "swift-shell.fetch.test"
    )

    let completed = FetchContractProjection.completedEvent(
        request: request,
        response: response,
        context: context
    )
    let chunk = FetchContractProjection.chunkEvent(
        request: request,
        chunkSize: 42,
        context: context
    )

    #expect(completed.kind == .event)
    #expect(completed.messageName == "fetch.response.completed")
    #expect(completed.source.id == "swift-shell.fetch.test")
    #expect(completed.actor.actorID == "swift-shell-test")
    #expect(completed.context["workspace_id"]?.stringValue == "workspace.fetch")
    #expect(completed.context["request_id"]?.stringValue == request.id)
    #expect(completed.target["url"]?.stringValue == request.url.absoluteString)
    #expect(completed.payload["request_id"]?.stringValue == request.id)
    #expect(completed.payload["status_code"]?.numberValue == 200)
    #expect(completed.payload["mime_type"]?.stringValue == "application/json")
    #expect(completed.payload["body_text"]?.stringValue == #"{"ok":true}"#)
    #expect(completed.meta["transport"]?.stringValue == "urlsession")

    #expect(chunk.kind == .event)
    #expect(chunk.messageName == "fetch.response.chunk")
    #expect(chunk.context["request_id"]?.stringValue == request.id)
    #expect(chunk.target["url"]?.stringValue == request.url.absoluteString)
    #expect(chunk.payload["chunk_size"]?.numberValue == 42)
    #expect(chunk.meta["transport"]?.stringValue == "urlsession")
}

@Test
func urlSessionFetchClientPerformsRequestsAgainstStubbedSession() async throws {
    let url = URL(string: "https://integritellent.test/fetch-perform-\(UUID().uuidString)")!
    await TestURLProtocol.register(
        .init(
            statusCode: 200,
            headers: ["Content-Type": "text/plain", "X-Test-Header": "fetch-perform"],
            chunks: [Data("hello fetch runtime".utf8)]
        ),
        for: url
    )
    defer {
        Task {
            await TestURLProtocol.unregister(url)
        }
    }

    let client = URLSessionFetchClient(session: makeStubbedURLSession())
    let response = try await client.perform(
        FetchRequest(url: url),
        policy: FetchPolicy(capabilityID: "cap.fetch")
    )

    #expect(response.head.statusCode == 200)
    #expect(response.head.mimeType == "text/plain")
    #expect(response.head.headers["X-Test-Header"] == "fetch-perform")
    #expect(response.bodyText == "hello fetch runtime")
}

@Test
func urlSessionFetchClientCanFailClosedOnNonSuccessStatus() async throws {
    let url = URL(string: "https://integritellent.test/fetch-status-\(UUID().uuidString)")!
    await TestURLProtocol.register(
        .init(
            statusCode: 503,
            headers: ["Content-Type": "text/plain"],
            chunks: [Data("maintenance window".utf8)]
        ),
        for: url
    )
    defer {
        Task {
            await TestURLProtocol.unregister(url)
        }
    }

    let client = URLSessionFetchClient(session: makeStubbedURLSession())

    do {
        _ = try await client.perform(
            FetchRequest(url: url),
            policy: FetchPolicy(capabilityID: "cap.fetch", failOnHTTPErrorStatus: true)
        )
        Issue.record("Expected fetch client to fail closed on configured non-success HTTP status.")
    } catch let error as FetchRuntimeError {
        #expect(error.errorDescription?.contains("HTTP 503") == true)
        #expect(error.errorDescription?.contains("maintenance window") == true)
    }
}

@Test
func urlSessionFetchClientCanStreamNonSuccessStatusAsStructuredResponseByDefault() async throws {
    let url = URL(string: "https://integritellent.test/fetch-stream-status-\(UUID().uuidString)")!
    await TestURLProtocol.register(
        .init(
            statusCode: 404,
            headers: ["Content-Type": "text/plain"],
            chunks: [Data("not found".utf8)]
        ),
        for: url
    )
    defer {
        Task {
            await TestURLProtocol.unregister(url)
        }
    }

    let client = URLSessionFetchClient(session: makeStubbedURLSession())
    let stream = client.stream(
        FetchRequest(url: url),
        policy: FetchPolicy(capabilityID: "cap.fetch")
    )

    var sawHeadStatus: Int?
    var completedResponse: FetchResponse?

    for try await event in stream {
        switch event {
        case .responseHead(let head):
            sawHeadStatus = head.statusCode
        case .chunk:
            break
        case .completed(let response):
            completedResponse = response
        }
    }

    #expect(sawHeadStatus == 404)
    #expect(completedResponse?.head.statusCode == 404)
    #expect(completedResponse?.bodyText == "not found")
}

@Test
func urlSessionFetchClientCanFailClosedOnStreamingNonSuccessStatus() async throws {
    let url = URL(string: "https://integritellent.test/fetch-stream-fail-status-\(UUID().uuidString)")!
    await TestURLProtocol.register(
        .init(
            statusCode: 500,
            headers: ["Content-Type": "text/plain"],
            chunks: [Data("stream failed".utf8)]
        ),
        for: url
    )
    defer {
        Task {
            await TestURLProtocol.unregister(url)
        }
    }

    let client = URLSessionFetchClient(session: makeStubbedURLSession())
    let stream = client.stream(
        FetchRequest(url: url),
        policy: FetchPolicy(capabilityID: "cap.fetch", failOnHTTPErrorStatus: true)
    )

    var sawHeadStatus: Int?

    do {
        for try await event in stream {
            if case .responseHead(let head) = event {
                sawHeadStatus = head.statusCode
            }
        }
        Issue.record("Expected streaming fetch to fail closed on configured non-success HTTP status.")
    } catch let error as FetchRuntimeError {
        #expect(sawHeadStatus == 500)
        #expect(error.errorDescription?.contains("HTTP 500") == true)
        #expect(error.errorDescription?.contains("stream failed") == true)
    }
}

@Test
func urlSessionFetchClientStreamMaterializesResponseThroughAccumulator() async throws {
    let url = URL(string: "https://integritellent.test/fetch-stream-\(UUID().uuidString)")!
    let bodyText = String(repeating: "stream-body-", count: 150)
    await TestURLProtocol.register(
        .init(
            statusCode: 200,
            headers: ["Content-Type": "text/plain"],
            chunks: [
                Data(bodyText.prefix(bodyText.count / 2).utf8),
                Data(bodyText.suffix(bodyText.count - (bodyText.count / 2)).utf8),
            ]
        ),
        for: url
    )
    defer {
        Task {
            await TestURLProtocol.unregister(url)
        }
    }

    let client = URLSessionFetchClient(session: makeStubbedURLSession())
    let accumulator = FetchStreamingAccumulator()
    let stream = client.stream(
        FetchRequest(url: url),
        policy: FetchPolicy(capabilityID: "cap.fetch", retainBodyDuringStreaming: false)
    )

    var sawResponseHead = false
    var sawCompletedBody = Data("placeholder".utf8)

    for try await event in stream {
        await accumulator.consume(event)
        switch event {
        case .responseHead:
            sawResponseHead = true
        case .chunk:
            break
        case .completed(let response):
            sawCompletedBody = response.body
        }
    }

    let materialized = await accumulator.materializedResponse()

    #expect(sawResponseHead)
    #expect(sawCompletedBody.isEmpty)
    #expect(materialized?.head.statusCode == 200)
    #expect(materialized?.bodyText == bodyText)
}

@Test
func openAICompatibleProviderSendParsesAssistantContentAndToolCalls() async throws {
    let body = Data(
        #"""
        {
          "choices": [
            {
              "message": {
                "content": "Structured reply",
                "tool_calls": [
                  {
                    "id": "tool.call.1",
                    "function": {
                      "name": "lookup_weather",
                      "arguments": "{\"city\":\"Paris\"}"
                    }
                  }
                ]
              }
            }
          ]
        }
        """#.utf8
    )
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            #expect(request.method == .post)
            return FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 200,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: body
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let response = try await provider.send(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "What is the weather?")]
        ),
        toolBridge: nil
    )

    #expect(response.message.content == "Structured reply")
    #expect(response.toolCalls.count == 1)
    #expect(response.toolCalls.first?.name == "lookup_weather")
    #expect(response.toolCalls.first?.arguments["city"]?.stringValue == "Paris")
}

@Test
func openAICompatibleProviderSendInvokesToolBridgeWithMatchingToolID() async throws {
    let body = Data(
        #"""
        {
          "choices": [
            {
              "message": {
                "content": "",
                "tool_calls": [
                  {
                    "id": "tool.call.weather",
                    "function": {
                      "name": "lookup_weather",
                      "arguments": "{\"city\":\"Paris\"}"
                    }
                  }
                ]
              }
            }
          ]
        }
        """#.utf8
    )
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 200,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: body
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )
    let invocationRecorder = ToolInvocationRecorder()
    let toolBridge = ToolCallBridge(
        lookupCapabilities: { _ in [] },
        invokeCapability: { capabilityID, arguments in
            await invocationRecorder.record(capabilityID: capabilityID, arguments: arguments)
            return KernelDispatchResult(accepted: true, message: "accepted")
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let response = try await provider.send(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Use the weather tool.")],
            tools: [
                LLMToolDefinition(
                    id: "cap.weather.lookup",
                    name: "lookup_weather",
                    summary: "Looks up weather."
                ),
            ]
        ),
        toolBridge: toolBridge
    )

    let invocations = await invocationRecorder.invocations

    #expect(response.toolCalls.count == 1)
    #expect(invocations.count == 1)
    #expect(invocations.first?.capabilityID == "cap.weather.lookup")
    #expect(invocations.first?.arguments["city"]?.stringValue == "Paris")
}

@Test
func openAICompatibleProviderSendPropagatesToolBridgeFailures() async throws {
    let body = Data(
        #"""
        {
          "choices": [
            {
              "message": {
                "content": "",
                "tool_calls": [
                  {
                    "id": "tool.call.failure",
                    "function": {
                      "name": "lookup_weather",
                      "arguments": "{\"city\":\"Paris\"}"
                    }
                  }
                ]
              }
            }
          ]
        }
        """#.utf8
    )
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 200,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: body
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )
    let toolBridge = ToolCallBridge(
        lookupCapabilities: { _ in [] },
        invokeCapability: { _, _ in
            throw FetchRuntimeError("tool bridge rejected invocation")
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    do {
        _ = try await provider.send(
            LLMRequest(
                model: "gpt-test",
                messages: [LLMMessage(role: .user, content: "Use the weather tool.")],
                tools: [
                    LLMToolDefinition(
                        id: "cap.weather.lookup",
                        name: "lookup_weather",
                        summary: "Looks up weather."
                    ),
                ]
            ),
            toolBridge: toolBridge
        )
        Issue.record("Expected OpenAI-compatible send to propagate tool bridge failures.")
    } catch let error as FetchRuntimeError {
        #expect(error.errorDescription == "tool bridge rejected invocation")
    }
}

@Test
func openAICompatibleProviderStreamAccumulatesFragmentedToolCalls() async throws {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 200,
        headers: ["Content-Type": "text/event-stream"],
        mimeType: "text/event-stream"
    )
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this stream test")
        },
        streamHandler: { _, _ in
            makeFetchStream(
                [
                    .responseHead(head),
                    .chunk(
                        Data(
                            """
                            data: {"choices":[{"delta":{"content":"Hel"}}]}\r
                            \r
                            data: {"choices":[{"delta":{"content":"lo","tool_calls":[{"index":0,"id":"call_1","function":{"name":"lookup_weather","arguments":"{\\"city\\""}}]}}]}\r
                            \r
                            """
                                .utf8
                        )
                    ),
                    .chunk(
                        Data(
                            """
                            data:{"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":":\\"Paris\\"}"}}]}}]}\r
                            \r
                            data:[DONE]\r
                            \r
                            """
                                .utf8
                        )
                    ),
                    .completed(FetchResponse(head: head, body: Data())),
                ]
            )
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Give me a tool call.")]
        ),
        toolBridge: nil
    )

    var startedProviderID: String?
    var textDeltas: [String] = []
    var streamedToolCalls: [LLMToolCall] = []
    var completedResponse: LLMResponse?

    for try await event in stream {
        switch event {
        case .started(let providerID):
            startedProviderID = providerID
        case .textDelta(let delta):
            textDeltas.append(delta)
        case .toolCall(let toolCall):
            streamedToolCalls.append(toolCall)
        case .completed(let response):
            completedResponse = response
        }
    }

    #expect(startedProviderID == provider.id)
    #expect(textDeltas == ["Hel", "lo"])
    #expect(streamedToolCalls.count == 1)
    #expect(streamedToolCalls.first?.name == "lookup_weather")
    #expect(streamedToolCalls.first?.arguments["city"]?.stringValue == "Paris")
    #expect(completedResponse?.message.content == "Hello")
    #expect(completedResponse?.toolCalls.count == 1)
    #expect(completedResponse?.toolCalls.first?.arguments["city"]?.stringValue == "Paris")
}

@Test
func openAICompatibleProviderStreamInvokesToolBridgeWhenArgumentsBecomeComplete() async throws {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 200,
        headers: ["Content-Type": "text/event-stream"],
        mimeType: "text/event-stream"
    )
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this stream tool bridge test")
        },
        streamHandler: { _, _ in
            makeFetchStream(
                [
                    .responseHead(head),
                    .chunk(
                        Data(
                            """
                            data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"call_1","function":{"name":"lookup_weather","arguments":"{\\"city\\""}}]}}]}\r
                            \r
                            data: {"choices":[{"delta":{"tool_calls":[{"index":0,"function":{"arguments":":\\"Paris\\"}"}}]}}]}\r
                            \r
                            data: [DONE]\r
                            \r
                            """
                                .utf8
                        )
                    ),
                    .completed(FetchResponse(head: head, body: Data())),
                ]
            )
        }
    )
    let invocationRecorder = ToolInvocationRecorder()
    let toolBridge = ToolCallBridge(
        lookupCapabilities: { _ in [] },
        invokeCapability: { capabilityID, arguments in
            await invocationRecorder.record(capabilityID: capabilityID, arguments: arguments)
            return KernelDispatchResult(accepted: true, message: "accepted")
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )
    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Use a streamed tool call.")],
            tools: [
                LLMToolDefinition(
                    id: "cap.weather.lookup",
                    name: "lookup_weather",
                    summary: "Looks up weather."
                ),
            ]
        ),
        toolBridge: toolBridge
    )

    var streamedToolCalls: [LLMToolCall] = []
    for try await event in stream {
        if case .toolCall(let toolCall) = event {
            streamedToolCalls.append(toolCall)
        }
    }
    let invocations = await invocationRecorder.invocations

    #expect(streamedToolCalls.count == 1)
    #expect(invocations.count == 1)
    #expect(invocations.first?.capabilityID == "cap.weather.lookup")
    #expect(invocations.first?.arguments["city"]?.stringValue == "Paris")
}

@Test
func openAICompatibleProviderStreamPropagatesToolBridgeFailures() async throws {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 200,
        headers: ["Content-Type": "text/event-stream"],
        mimeType: "text/event-stream"
    )
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this streaming tool bridge failure test")
        },
        streamHandler: { _, _ in
            makeFetchStream(
                [
                    .responseHead(head),
                    .chunk(
                        Data(
                            """
                            data: {"choices":[{"delta":{"tool_calls":[{"index":0,"id":"call_1","function":{"name":"lookup_weather","arguments":"{\\"city\\":\\"Paris\\"}"}}]}}]}\r
                            \r
                            data: [DONE]\r
                            \r
                            """
                                .utf8
                        )
                    ),
                    .completed(FetchResponse(head: head, body: Data())),
                ]
            )
        }
    )
    let toolBridge = ToolCallBridge(
        lookupCapabilities: { _ in [] },
        invokeCapability: { _, _ in
            throw FetchRuntimeError("streaming tool bridge rejected invocation")
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Use a streamed tool call.")],
            tools: [
                LLMToolDefinition(
                    id: "cap.weather.lookup",
                    name: "lookup_weather",
                    summary: "Looks up weather."
                ),
            ]
        ),
        toolBridge: toolBridge
    )

    var started = false
    do {
        for try await event in stream {
            if case .started = event {
                started = true
            }
        }
        Issue.record("Expected streaming tool bridge failures to terminate the stream with an error.")
    } catch let error as FetchRuntimeError {
        #expect(started)
        #expect(error.errorDescription == "streaming tool bridge rejected invocation")
    } catch {
        Issue.record("Expected FetchRuntimeError, got \(error)")
    }
}

@Test
func openAICompatibleProviderStreamFailsOnMalformedSSEPayload() async {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 200,
        headers: ["Content-Type": "text/event-stream"],
        mimeType: "text/event-stream"
    )
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this malformed SSE test")
        },
        streamHandler: { _, _ in
            makeFetchStream(
                [
                    .responseHead(head),
                    .chunk(
                        Data(
                            """
                            data: {"choices":[{"delta":{"content":"ok"}}]}\r
                            \r
                            data: {"choices":[{"delta":{"content":"broken"}}]\r
                            \r
                            """
                                .utf8
                        )
                    ),
                ]
            )
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Stream malformed SSE.")]
        ),
        toolBridge: nil
    )

    var started = false
    var sawCompleted = false

    do {
        for try await event in stream {
            switch event {
            case .started:
                started = true
            case .completed:
                sawCompleted = true
            case .textDelta, .toolCall:
                break
            }
        }
        Issue.record("Expected malformed SSE payload to terminate the stream with an error.")
    } catch {
        #expect(started)
        #expect(!sawCompleted)
    }
}

@Test
func openAICompatibleProviderSendRejectsNonSuccessHTTPResponses() async {
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 429,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: Data(
                    #"""
                    {
                      "error": {
                        "message": "rate limit exceeded",
                        "type": "rate_limit",
                        "code": "too_many_requests"
                      }
                    }
                    """#.utf8
                )
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    do {
        _ = try await provider.send(
            LLMRequest(
                model: "gpt-test",
                messages: [LLMMessage(role: .user, content: "Fail with provider rejection.")]
            ),
            toolBridge: nil
        )
        Issue.record("Expected provider send to reject non-success HTTP responses.")
    } catch let error as LLMRuntimeError {
        #expect(error.errorDescription?.contains("HTTP 429") == true)
        #expect(error.errorDescription?.contains("rate limit exceeded") == true)
    } catch {
        Issue.record("Expected LLMRuntimeError, got \(error)")
    }
}

@Test
func openAICompatibleProviderSendRejectsInvalidJSONResponses() async {
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 200,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: Data("not-json".utf8)
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    do {
        _ = try await provider.send(
            LLMRequest(
                model: "gpt-test",
                messages: [LLMMessage(role: .user, content: "Return invalid JSON.")]
            ),
            toolBridge: nil
        )
        Issue.record("Expected provider send to reject invalid JSON responses.")
    } catch let error as LLMRuntimeError {
        #expect(error.errorDescription?.contains("invalid JSON response") == true)
        #expect(error.errorDescription?.contains("not-json") == true)
    } catch {
        Issue.record("Expected LLMRuntimeError, got \(error)")
    }
}

@Test
func openAICompatibleProviderSendRejectsResponsesWithoutChoices() async {
    let fetchClient = MockFetchClient(
        performHandler: { request, _ in
            FetchResponse(
                head: FetchResponseHead(
                    requestID: request.id,
                    url: request.url,
                    statusCode: 200,
                    headers: ["Content-Type": "application/json"],
                    mimeType: "application/json"
                ),
                body: Data(#"{"choices":[]}"#.utf8)
            )
        },
        streamHandler: { _, _ in
            makeFetchStream([])
        }
    )
    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    do {
        _ = try await provider.send(
            LLMRequest(
                model: "gpt-test",
                messages: [LLMMessage(role: .user, content: "Return no choices.")]
            ),
            toolBridge: nil
        )
        Issue.record("Expected provider send to reject responses without choices.")
    } catch let error as LLMRuntimeError {
        #expect(error.errorDescription == "OpenAI-compatible provider returned no choices.")
    } catch {
        Issue.record("Expected LLMRuntimeError, got \(error)")
    }
}

@Test
func openAICompatibleProviderStreamRejectsNonSuccessHTTPResponses() async {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 503,
        headers: ["Content-Type": "application/json"],
        mimeType: "application/json"
    )
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this streaming provider rejection test")
        },
        streamHandler: { _, _ in
            makeFetchStream(
                [
                    .responseHead(head),
                    .chunk(
                        Data(
                            #"""
                            {
                              "error": {
                                "message": "upstream overloaded",
                                "type": "server_error",
                                "code": "overloaded"
                              }
                            }
                            """#.utf8
                        )
                    ),
                    .completed(FetchResponse(head: head, body: Data())),
                ]
            )
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Fail with provider rejection.")]
        ),
        toolBridge: nil
    )

    var started = false
    do {
        for try await event in stream {
            if case .started = event {
                started = true
            }
        }
        Issue.record("Expected provider stream to reject non-success HTTP responses.")
    } catch let error as LLMRuntimeError {
        #expect(started)
        #expect(error.errorDescription?.contains("HTTP 503") == true)
        #expect(error.errorDescription?.contains("upstream overloaded") == true)
    } catch {
        Issue.record("Expected LLMRuntimeError, got \(error)")
    }
}

@Test
func openAICompatibleProviderStreamCancelsUnderlyingFetchStreamWhenConsumerTaskIsCancelled() async throws {
    let head = FetchResponseHead(
        requestID: UUID().uuidString,
        url: URL(string: "https://api.example.com/v1/chat/completions")!,
        statusCode: 200,
        headers: ["Content-Type": "text/event-stream"],
        mimeType: "text/event-stream"
    )
    let cancellationProbe = CancellationProbe()
    let startedProbe = CancellationProbe()
    let fetchClient = MockFetchClient(
        performHandler: { _, _ in
            throw FetchRuntimeError("perform path not used in this cancellation test")
        },
        streamHandler: { _, _ in
            makeCancellableFetchStream(head: head, cancellationProbe: cancellationProbe)
        }
    )

    let provider = OpenAICompatibleProvider(
        fetchClient: fetchClient,
        configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.example.com/v1")!)
    )

    let stream = provider.stream(
        LLMRequest(
            model: "gpt-test",
            messages: [LLMMessage(role: .user, content: "Cancel this stream.")]
        ),
        toolBridge: nil
    )

    let consumerTask = Task {
        do {
            for try await event in stream {
                if case .started = event {
                    await startedProbe.markCancelled()
                }
            }
        } catch {}
    }

    try await waitForProbe(startedProbe)
    consumerTask.cancel()
    _ = await consumerTask.result
    try await waitForProbe(cancellationProbe)

    #expect(await cancellationProbe.wasCancelled())
}

private struct StubbedHTTPResponse {
    var statusCode: Int
    var headers: [String: String]
    var chunks: [Data]
}

private final class TestURLProtocol: URLProtocol, @unchecked Sendable {
    private static let registry = TestURLProtocolRegistry()

    override class func canInit(with request: URLRequest) -> Bool {
        true
    }

    override class func canonicalRequest(for request: URLRequest) -> URLRequest {
        request
    }

    override func startLoading() {
        Task {
            guard let url = request.url,
                  let response = await Self.registry.response(for: url),
                  let client else {
                client?.urlProtocol(self, didFailWithError: URLError(.badServerResponse))
                return
            }

            let httpResponse = HTTPURLResponse(
                url: url,
                statusCode: response.statusCode,
                httpVersion: "HTTP/1.1",
                headerFields: response.headers
            )!
            client.urlProtocol(self, didReceive: httpResponse, cacheStoragePolicy: .notAllowed)
            for chunk in response.chunks {
                client.urlProtocol(self, didLoad: chunk)
            }
            client.urlProtocolDidFinishLoading(self)
        }
    }

    override func stopLoading() {}

    static func register(_ response: StubbedHTTPResponse, for url: URL) async {
        await registry.register(response, for: url)
    }

    static func unregister(_ url: URL) async {
        await registry.unregister(url)
    }
}

private actor TestURLProtocolRegistry {
    private var responses: [String: StubbedHTTPResponse] = [:]

    func register(_ response: StubbedHTTPResponse, for url: URL) {
        responses[url.absoluteString] = response
    }

    func unregister(_ url: URL) {
        responses.removeValue(forKey: url.absoluteString)
    }

    func response(for url: URL) -> StubbedHTTPResponse? {
        responses[url.absoluteString]
    }
}

private struct MockFetchClient: FetchClient {
    var performHandler: @Sendable (FetchRequest, FetchPolicy) async throws -> FetchResponse
    var streamHandler: @Sendable (FetchRequest, FetchPolicy) -> FetchStreaming

    func perform(_ request: FetchRequest, policy: FetchPolicy) async throws -> FetchResponse {
        try await performHandler(request, policy)
    }

    func stream(_ request: FetchRequest, policy: FetchPolicy) -> FetchStreaming {
        streamHandler(request, policy)
    }
}

private actor CancellationProbe {
    private var cancelled = false

    func markCancelled() {
        cancelled = true
    }

    func wasCancelled() -> Bool {
        cancelled
    }
}

private actor ToolInvocationRecorder {
    struct Invocation: Sendable, Hashable {
        var capabilityID: String
        var arguments: [String: JSONValue]
    }

    private(set) var invocations: [Invocation] = []

    func record(capabilityID: String, arguments: [String: JSONValue]) {
        invocations.append(Invocation(capabilityID: capabilityID, arguments: arguments))
    }
}

private func makeStubbedURLSession() -> URLSession {
    let configuration = URLSessionConfiguration.ephemeral
    configuration.protocolClasses = [TestURLProtocol.self]
    return URLSession(configuration: configuration)
}

private func makeFetchStream(_ events: [FetchStreamEvent]) -> FetchStreaming {
    FetchStreaming(
        stream: AsyncThrowingStream { continuation in
            Task {
                for event in events {
                    continuation.yield(event)
                }
                continuation.finish()
            }
        },
        cancel: {}
    )
}

private func makeCancellableFetchStream(
    head: FetchResponseHead,
    cancellationProbe: CancellationProbe
) -> FetchStreaming {
    FetchStreaming(
        stream: AsyncThrowingStream { continuation in
            let producer = Task {
                continuation.yield(.responseHead(head))
                do {
                    while !Task.isCancelled {
                        try await Task.sleep(for: .milliseconds(50))
                    }
                } catch {
                    continuation.finish(throwing: error)
                    return
                }
                continuation.finish()
            }

            continuation.onTermination = { @Sendable _ in
                producer.cancel()
            }
        },
        cancel: {
            Task {
                await cancellationProbe.markCancelled()
            }
        }
    )
}

private func waitForProbe(
    _ probe: CancellationProbe,
    timeout: Duration = .seconds(2)
) async throws {
    let deadline = ContinuousClock.now + timeout
    var success = false

    while ContinuousClock.now < deadline {
        if await probe.wasCancelled() {
            success = true
            break
        }
        try await Task.sleep(for: .milliseconds(10))
    }

    #expect(success)
}
