import Foundation
import KernelBridge

public enum FetchMethod: String, Sendable, Hashable, Codable {
    case get = "GET"
    case post = "POST"
    case put = "PUT"
    case patch = "PATCH"
    case delete = "DELETE"
}

public struct FetchPolicy: Sendable, Hashable {
    public var timeout: TimeInterval
    public var allowsCellularAccess: Bool
    public var cachePolicy: URLRequest.CachePolicy
    public var capabilityID: String?
    public var retainBodyDuringStreaming: Bool
    public var failOnHTTPErrorStatus: Bool

    public init(
        timeout: TimeInterval = 30,
        allowsCellularAccess: Bool = true,
        cachePolicy: URLRequest.CachePolicy = .useProtocolCachePolicy,
        capabilityID: String? = nil,
        retainBodyDuringStreaming: Bool = true,
        failOnHTTPErrorStatus: Bool = false
    ) {
        self.timeout = timeout
        self.allowsCellularAccess = allowsCellularAccess
        self.cachePolicy = cachePolicy
        self.capabilityID = capabilityID
        self.retainBodyDuringStreaming = retainBodyDuringStreaming
        self.failOnHTTPErrorStatus = failOnHTTPErrorStatus
    }
}

public struct FetchRequest: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var url: URL
    public var method: FetchMethod
    public var headers: [String: String]
    public var body: Data?

    public init(
        id: String = UUID().uuidString,
        url: URL,
        method: FetchMethod = .get,
        headers: [String: String] = [:],
        body: Data? = nil
    ) {
        self.id = id
        self.url = url
        self.method = method
        self.headers = headers
        self.body = body
    }

    func makeURLRequest(policy: FetchPolicy) -> URLRequest {
        var request = URLRequest(url: url, cachePolicy: policy.cachePolicy, timeoutInterval: policy.timeout)
        request.httpMethod = method.rawValue
        request.allowsCellularAccess = policy.allowsCellularAccess
        request.httpBody = body
        for (header, value) in headers {
            request.setValue(value, forHTTPHeaderField: header)
        }
        return request
    }
}

public struct FetchResponseHead: Sendable, Hashable, Codable {
    public var requestID: String
    public var url: URL
    public var statusCode: Int
    public var headers: [String: String]
    public var mimeType: String?

    public init(requestID: String, url: URL, statusCode: Int, headers: [String: String], mimeType: String?) {
        self.requestID = requestID
        self.url = url
        self.statusCode = statusCode
        self.headers = headers
        self.mimeType = mimeType
    }
}

public struct FetchResponse: Sendable, Hashable, Codable {
    public var head: FetchResponseHead
    public var body: Data

    public init(head: FetchResponseHead, body: Data) {
        self.head = head
        self.body = body
    }

    public var bodyText: String? {
        String(data: body, encoding: .utf8)
    }

    public func makeKernelPayload() -> [String: JSONValue] {
        [
            "request_id": .string(head.requestID),
            "url": .string(head.url.absoluteString),
            "status_code": .number(Double(head.statusCode)),
            "mime_type": head.mimeType.map(JSONValue.string) ?? .null,
            "body_text": bodyText.map(JSONValue.string) ?? .null,
        ]
    }
}

public enum FetchStreamEvent: Sendable, Hashable {
    case responseHead(FetchResponseHead)
    case chunk(Data)
    case completed(FetchResponse)
}

public protocol FetchClient: Sendable {
    func perform(_ request: FetchRequest, policy: FetchPolicy) async throws -> FetchResponse
    func stream(_ request: FetchRequest, policy: FetchPolicy) -> FetchStreaming
}
