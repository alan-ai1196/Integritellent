import FetchRuntime
import Foundation
import KernelBridge
import LLMRuntime

public struct SwiftShellEnvironment {
    public let bridge: any ShellKernelBridge
    public let fetchClient: any FetchClient
    public let openAIProvider: OpenAICompatibleProvider
    public let localProvider: LocalLLMProvider

    public init(
        bridge: any ShellKernelBridge,
        fetchClient: any FetchClient,
        openAIProvider: OpenAICompatibleProvider,
        localProvider: LocalLLMProvider
    ) {
        self.bridge = bridge
        self.fetchClient = fetchClient
        self.openAIProvider = openAIProvider
        self.localProvider = localProvider
    }

    public static func bootstrapPreview() -> SwiftShellEnvironment {
        let previewTransport = PreviewKernelTransport()
        let transport: any FlatKernelBridgeTransport
        if let hostURL = KernelBridgeHostLocator().locate() {
            transport = ProcessBackedKernelTransport(hostURL: hostURL, fallback: previewTransport)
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
            localProvider: localProvider
        )
    }

    public var providerDisplayNames: [String] {
        providerCatalog.displayNames
    }

    public var fetchRuntimeSummary: String {
        "URLSession-backed request/response + streaming transport scaffold."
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
