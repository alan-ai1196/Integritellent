import FetchRuntime
import Foundation
import KernelBridge
import LLMRuntime
import Testing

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
