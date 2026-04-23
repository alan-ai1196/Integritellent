import Foundation

public struct FetchRuntimeError: Error, LocalizedError {
    public var message: String

    public init(_ message: String) {
        self.message = message
    }

    public var errorDescription: String? {
        message
    }
}

public final class URLSessionFetchClient: FetchClient {
    private let session: URLSession

    public init(session: URLSession = .shared) {
        self.session = session
    }

    public func perform(_ request: FetchRequest, policy: FetchPolicy) async throws -> FetchResponse {
        let urlRequest = request.makeURLRequest(policy: policy)
        let (body, response) = try await session.data(for: urlRequest)
        let head = try responseHead(for: request, response: response)
        return FetchResponse(head: head, body: body)
    }

    public func stream(_ request: FetchRequest, policy: FetchPolicy) -> FetchStreaming {
        let streamTask = Task(priority: .userInitiated) {
            try await streamResponse(for: request, policy: policy)
        }

        let stream = AsyncThrowingStream<FetchStreamEvent, Error> { continuation in
            let relayTask = Task(priority: .userInitiated) {
                do {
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

        return FetchStreaming(
            stream: stream,
            cancel: {
                streamTask.cancel()
            }
        )
    }

    private func responseHead(for request: FetchRequest, response: URLResponse) throws -> FetchResponseHead {
        guard let httpResponse = response as? HTTPURLResponse else {
            throw FetchRuntimeError("Expected HTTPURLResponse for \(request.url.absoluteString).")
        }

        let headers = httpResponse.allHeaderFields.reduce(into: [String: String]()) { partialResult, pair in
            guard let key = pair.key as? String else { return }
            partialResult[key] = String(describing: pair.value)
        }

        return FetchResponseHead(
            requestID: request.id,
            url: request.url,
            statusCode: httpResponse.statusCode,
            headers: headers,
            mimeType: httpResponse.mimeType
        )
    }

    private func streamResponse(
        for request: FetchRequest,
        policy: FetchPolicy
    ) async throws -> AsyncThrowingStream<FetchStreamEvent, Error> {
        let urlRequest = request.makeURLRequest(policy: policy)
        let (bytes, response) = try await session.bytes(for: urlRequest)
        let head = try responseHead(for: request, response: response)

        return AsyncThrowingStream { continuation in
            continuation.yield(.responseHead(head))

            let producer = Task(priority: .userInitiated) {
                var chunkBuffer = Data()
                var fullBody = Data()

                do {
                    for try await byte in bytes {
                        try Task.checkCancellation()
                        chunkBuffer.append(byte)
                        if policy.retainBodyDuringStreaming {
                            fullBody.append(byte)
                        }

                        if chunkBuffer.count >= 1024 {
                            continuation.yield(.chunk(chunkBuffer))
                            chunkBuffer.removeAll(keepingCapacity: true)
                        }
                    }

                    if !chunkBuffer.isEmpty {
                        continuation.yield(.chunk(chunkBuffer))
                    }

                    continuation.yield(
                        .completed(
                            FetchResponse(
                                head: head,
                                body: policy.retainBodyDuringStreaming ? fullBody : Data()
                            )
                        )
                    )
                    continuation.finish()
                } catch {
                    continuation.finish(throwing: error)
                }
            }

            continuation.onTermination = { @Sendable _ in
                producer.cancel()
            }
        }
    }
}
