import Foundation

public struct LLMProviderDescriptor: Sendable, Hashable, Identifiable {
    public var id: String
    public var displayName: String

    public init(id: String, displayName: String) {
        self.id = id
        self.displayName = displayName
    }
}

public struct LLMProviderCatalog: Sendable, Hashable {
    public var providers: [LLMProviderDescriptor]

    public init(providers: [LLMProviderDescriptor]) {
        self.providers = providers
    }

    public var displayNames: [String] {
        providers.map(\.displayName)
    }
}
