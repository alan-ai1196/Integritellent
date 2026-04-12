import FetchRuntime
import Foundation
import KernelBridge
import LLMRuntime

public struct SwiftShellEnvironment {
    public let bridge: any ShellKernelBridge
    public let fetchClient: any FetchClient
    public let openAIProvider: OpenAICompatibleProvider
    public let localProvider: LocalLLMProvider
    public let bridgeRuntimeConfiguration: ProcessTransportConfiguration

    public init(
        bridge: any ShellKernelBridge,
        fetchClient: any FetchClient,
        openAIProvider: OpenAICompatibleProvider,
        localProvider: LocalLLMProvider,
        bridgeRuntimeConfiguration: ProcessTransportConfiguration = ProcessTransportConfiguration()
    ) {
        self.bridge = bridge
        self.fetchClient = fetchClient
        self.openAIProvider = openAIProvider
        self.localProvider = localProvider
        self.bridgeRuntimeConfiguration = bridgeRuntimeConfiguration
    }

    public static func bootstrapPreview() -> SwiftShellEnvironment {
        let previewTransport = PreviewKernelTransport()
        let bridgeRuntimeConfiguration = ProcessTransportConfiguration.fromEnvironment(ProcessInfo.processInfo.environment)
        let transport: any FlatKernelBridgeTransport
        if let hostURL = KernelBridgeHostLocator().locate() {
            transport = ProcessBackedKernelTransport(
                hostURL: hostURL,
                fallback: previewTransport,
                configuration: bridgeRuntimeConfiguration
            )
        } else {
            transport = previewTransport
        }

        let bridge = ShellKernelBridgeClient(transport: transport)
        let fetchClient = URLSessionFetchClient()
        let openAIProvider = OpenAICompatibleProvider(
            fetchClient: fetchClient,
            configuration: OpenAIProviderConfiguration(baseURL: URL(string: "https://api.openai.com/v1")!)
        )
        let localProvider = LocalLLMProvider(
            fetchClient: fetchClient,
            endpoint: URL(string: "http://localhost:11434/v1")!
        )

        return SwiftShellEnvironment(
            bridge: bridge,
            fetchClient: fetchClient,
            openAIProvider: openAIProvider,
            localProvider: localProvider,
            bridgeRuntimeConfiguration: bridgeRuntimeConfiguration
        )
    }

    public var providerDisplayNames: [String] {
        providerCatalog.displayNames
    }

    public var fetchRuntimeSummary: String {
        "URLSession-backed request/response + streaming transport scaffold."
    }

    public var bridgeRuntimeSummaryLines: [String] {
        [
            "Workspace DB: \(bridgeRuntimeConfiguration.effectiveWorkspaceDatabasePath ?? "default runtime path")",
            "Template registry roots: templates=\(bridgeRuntimeConfiguration.templatesDirectory ?? "default discovery"), appdata=\(bridgeRuntimeConfiguration.appDataDirectory ?? "default appdata")",
        ]
    }

    public var providerCatalog: LLMProviderCatalog {
        LLMProviderCatalog(
            providers: [
                LLMProviderDescriptor(id: openAIProvider.id, displayName: openAIProvider.displayName),
                LLMProviderDescriptor(id: localProvider.id, displayName: localProvider.displayName),
            ]
        )
    }
}
