import Foundation

public final class FetchStreaming: AsyncSequence, @unchecked Sendable {
    public typealias Element = FetchStreamEvent

    private let baseStream: AsyncThrowingStream<FetchStreamEvent, Error>
    private let cancelHandler: @Sendable () -> Void

    public init(
        stream: AsyncThrowingStream<FetchStreamEvent, Error>,
        cancel: @escaping @Sendable () -> Void
    ) {
        self.baseStream = stream
        self.cancelHandler = cancel
    }

    public func cancel() {
        cancelHandler()
    }

    public func makeAsyncIterator() -> AsyncThrowingStream<FetchStreamEvent, Error>.AsyncIterator {
        baseStream.makeAsyncIterator()
    }
}
