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

@Test
func templateRegistryQueryMergesWithConfiguredDefaults() {
    let defaults = TemplateRegistryQuery(
        templatesDirectory: "/tmp/templates",
        appDataDirectory: "/tmp/appdata"
    )

    let merged = TemplateRegistryQuery(appDataDirectory: "/tmp/isolated-appdata").merged(over: defaults)

    #expect(merged?.templatesDirectory == "/tmp/templates")
    #expect(merged?.appDataDirectory == "/tmp/isolated-appdata")
}

@Test
func processTransportConfigurationReadsRuntimeOverridesFromEnvironment() {
    let configuration = ProcessTransportConfiguration.fromEnvironment(
        [
            "INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB": " /tmp/swift-shell.db ",
            "INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR": "/tmp/templates",
            "INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR": "/tmp/appdata",
        ]
    )

    #expect(configuration.workspaceDatabasePath == "/tmp/swift-shell.db")
    #expect(configuration.templatesDirectory == "/tmp/templates")
    #expect(configuration.appDataDirectory == "/tmp/appdata")
    #expect(configuration.effectiveWorkspaceDatabasePath == "/tmp/swift-shell.db")
    #expect(
        configuration.templateRegistryQuery ==
        TemplateRegistryQuery(
            templatesDirectory: "/tmp/templates",
            appDataDirectory: "/tmp/appdata"
        )
    )
}

@Test
func processTransportConfigurationDerivesWorkspaceDatabasePathFromAppDataDirectory() {
    let configuration = ProcessTransportConfiguration(appDataDirectory: "/tmp/isolated-appdata")

    #expect(configuration.workspaceDatabasePath == nil)
    #expect(configuration.effectiveWorkspaceDatabasePath == "/tmp/isolated-appdata/workspace/integritellent.db")
}

@Test
func hostBackedBridgeUsesIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let configuration = ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: configuration
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let exportResult = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: workspace.workspaceID,
            name: "Host Smoke Template",
            description: "Host-backed template export smoke",
            targetUserTemplateLibrary: true
        )
    )
    let catalog = try await bridge.queryTemplateRegistry()

    #expect(fileManager.fileExists(atPath: exportResult.zipPath))
    #expect(exportResult.zipPath.contains(appDataDirectory.path))
    #expect(catalog.user.contains(where: { $0.name == "Host Smoke Template" }))
}

@Test
func hostBackedBridgeImportsTemplateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-import-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let configuration = ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: configuration
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let exportResult = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: workspace.workspaceID,
            name: "Host Import Smoke Template",
            description: "Host-backed template import smoke",
            targetUserTemplateLibrary: true
        )
    )
    let importResult = try await bridge.importTemplate(
        TemplateImportRequest(
            zipPath: exportResult.zipPath,
            appDataDirectory: appDataDirectory.path
        )
    )
    let importedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: importResult.workspaceID)

    #expect(importResult.workspaceRoot.contains(appDataDirectory.path))
    #expect(importedWorkspace.workspaceID == importResult.workspaceID)
    #expect(importResult.readmePath?.contains(appDataDirectory.path) == true)
    #expect(importResult.shareCardPath?.contains(appDataDirectory.path) == true)
}
