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

@Test
func previewBridgeExposesTemplateRegistry() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let catalog = try await bridge.queryTemplateRegistry()

    #expect(!catalog.builtIn.isEmpty)
    #expect(catalog.builtIn.first?.templateKind == "template_release_projection")
}

@Test
func previewBridgeExportsTemplateProjection() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let result = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: "workspace.preview",
            name: "Preview Template",
            description: "Preview export"
        )
    )

    #expect(result.templateKind == "template_release_projection")
    #expect(result.templatePromotionState == "candidate")
    #expect(!result.narrativeRefs.isEmpty)
}

@Test
func previewBridgeImportsTemplateProjection() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let result = try await bridge.importTemplate(
        TemplateImportRequest(zipPath: "preview://templates/getting-started.integritellent-template.zip")
    )

    #expect(result.workspaceID == "workspace.preview.imported")
    #expect(!result.narrativeRefs.isEmpty)
}

@Test
func templateRegistryCatalogFiltersStructuredFields() {
    let results = TemplateRegistryCatalog.preview.filteredEntries(
        query: "getting",
        source: .builtIn
    )

    #expect(results.count == 1)
    #expect(results.first?.id == "getting-started")
}
