import Foundation

public final class LLMStreaming: AsyncSequence, @unchecked Sendable {
    public typealias Element = LLMStreamEvent

    private let baseStream: AsyncThrowingStream<LLMStreamEvent, Error>
    private let cancelHandler: @Sendable () -> Void

    public init(
        stream: AsyncThrowingStream<LLMStreamEvent, Error>,
        cancel: @escaping @Sendable () -> Void
    ) {
        self.baseStream = stream
        self.cancelHandler = cancel
    }

    public func cancel() {
        cancelHandler()
    }

    public func makeAsyncIterator() -> AsyncThrowingStream<LLMStreamEvent, Error>.AsyncIterator {
        baseStream.makeAsyncIterator()
    }
}
