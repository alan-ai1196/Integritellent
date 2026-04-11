import FetchRuntime
import Foundation
import KernelBridge
import LLMRuntime
import Testing

@Test
func kernelBridgeCodecRoundTripsWorkspace() throws {
    let codec = KernelBridgeCodec()
    let data = try codec.encodeWorkspace(.bootstrap)
    let decoded = try codec.decodeWorkspace(from: data)

    #expect(decoded.workspaceID == WorkspaceGraphSnapshot.bootstrap.workspaceID)
    #expect(decoded.nodes.count == WorkspaceGraphSnapshot.bootstrap.nodes.count)
}

@Test
func fetchRequestBuilderAddsAuthorizationHeader() {
    let request = FetchRequest(url: URL(string: "https://example.com")!)
    let authorized = FetchRequestBuilder.authorized(request: request, bearerToken: "token-123")

    #expect(authorized.headers["Authorization"] == "Bearer token-123")
}

@Test
func capabilityDescriptorsProjectIntoToolDefinitions() {
    let definitions = ToolCallBridge.toolDefinitions(
        from: [
            CapabilityDescriptor(
                id: "cap.fetch",
                name: "builtin.fetch",
                kind: "network.fetch",
                summary: "Fetches remote content."
            )
        ]
    )

    #expect(definitions.count == 1)
    #expect(definitions.first?.name == "builtin.fetch")
}
