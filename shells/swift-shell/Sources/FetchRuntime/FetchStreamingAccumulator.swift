import Foundation

public actor FetchStreamingAccumulator {
    private var head: FetchResponseHead?
    private var buffer = Data()

    public init() {}

    public func consume(_ event: FetchStreamEvent) {
        switch event {
        case .responseHead(let responseHead):
            head = responseHead
        case .chunk(let chunk):
            buffer.append(chunk)
        case .completed(let response):
            head = response.head
            if !response.body.isEmpty {
                buffer = response.body
            }
        }
    }

    public func materializedResponse() -> FetchResponse? {
        guard let head else { return nil }
        return FetchResponse(head: head, body: buffer)
    }
}
