import Foundation

public enum FetchRequestBuilder {
    public static func jsonRequest<Payload: Encodable>(
        url: URL,
        method: FetchMethod = .post,
        headers: [String: String] = [:],
        payload: Payload,
        encoder: JSONEncoder = JSONEncoder()
    ) throws -> FetchRequest {
        var mergedHeaders = headers
        mergedHeaders["Content-Type"] = "application/json"

        return FetchRequest(
            url: url,
            method: method,
            headers: mergedHeaders,
            body: try encoder.encode(payload)
        )
    }

    public static func authorized(
        request: FetchRequest,
        bearerToken: String?
    ) -> FetchRequest {
        guard let bearerToken, !bearerToken.isEmpty else {
            return request
        }

        var headers = request.headers
        headers["Authorization"] = "Bearer \(bearerToken)"

        return FetchRequest(
            id: request.id,
            url: request.url,
            method: request.method,
            headers: headers,
            body: request.body
        )
    }
}
