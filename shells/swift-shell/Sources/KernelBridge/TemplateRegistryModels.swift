import Foundation

public struct TemplateRegistryIncludes: Sendable, Hashable, Codable {
    public var urls: Bool
    public var scroll: Bool
    public var screenshot: Bool
    public var mhtml: Bool

    public init(urls: Bool, scroll: Bool, screenshot: Bool, mhtml: Bool) {
        self.urls = urls
        self.scroll = scroll
        self.screenshot = screenshot
        self.mhtml = mhtml
    }
}

public struct TemplateRegistryEntry: Sendable, Hashable, Codable, Identifiable {
    public var id: String
    public var name: String
    public var description: String?
    public var tabCount: Int
    public var paneCount: Int
    public var templateKind: String
    public var templatePromotionState: String
    public var sourceAssetRef: String?
    public var sourceRevisionRef: String?
    public var sourceWorkspaceRef: String?
    public var narrativeRefs: [String]
    public var included: TemplateRegistryIncludes
    public var zipPath: String
    public var folderPath: String
    public var readmePath: String?
    public var shareCardPath: String?
    public var source: String

    public init(
        id: String,
        name: String,
        description: String?,
        tabCount: Int,
        paneCount: Int,
        templateKind: String,
        templatePromotionState: String,
        sourceAssetRef: String?,
        sourceRevisionRef: String?,
        sourceWorkspaceRef: String?,
        narrativeRefs: [String],
        included: TemplateRegistryIncludes,
        zipPath: String,
        folderPath: String,
        readmePath: String?,
        shareCardPath: String?,
        source: String
    ) {
        self.id = id
        self.name = name
        self.description = description
        self.tabCount = tabCount
        self.paneCount = paneCount
        self.templateKind = templateKind
        self.templatePromotionState = templatePromotionState
        self.sourceAssetRef = sourceAssetRef
        self.sourceRevisionRef = sourceRevisionRef
        self.sourceWorkspaceRef = sourceWorkspaceRef
        self.narrativeRefs = narrativeRefs
        self.included = included
        self.zipPath = zipPath
        self.folderPath = folderPath
        self.readmePath = readmePath
        self.shareCardPath = shareCardPath
        self.source = source
    }
}

public struct TemplateRegistryCatalog: Sendable, Hashable, Codable {
    public var builtIn: [TemplateRegistryEntry]
    public var user: [TemplateRegistryEntry]

    public init(builtIn: [TemplateRegistryEntry], user: [TemplateRegistryEntry]) {
        self.builtIn = builtIn
        self.user = user
    }

    public static let preview = TemplateRegistryCatalog(
        builtIn: [
            TemplateRegistryEntry(
                id: "getting-started",
                name: "Getting Started",
                description: "Release projection for onboarding.",
                tabCount: 2,
                paneCount: 2,
                templateKind: "template_release_projection",
                templatePromotionState: "published",
                sourceAssetRef: nil,
                sourceRevisionRef: nil,
                sourceWorkspaceRef: "template.getting-started",
                narrativeRefs: ["README_share.md", "share_card.txt"],
                included: TemplateRegistryIncludes(urls: false, scroll: false, screenshot: false, mhtml: false),
                zipPath: "templates/getting-started/getting-started.integritellent-template.zip",
                folderPath: "templates/getting-started",
                readmePath: "templates/getting-started/README_share.md",
                shareCardPath: "templates/getting-started/share_card.txt",
                source: "built_in"
            )
        ],
        user: []
    )

    public var allEntries: [TemplateRegistryEntry] {
        builtIn + user
    }

    public func entries(for source: TemplateRegistrySourceFilter) -> [TemplateRegistryEntry] {
        switch source {
        case .all:
            return allEntries
        case .builtIn:
            return builtIn
        case .user:
            return user
        }
    }

    public func filteredEntries(query: String, source: TemplateRegistrySourceFilter) -> [TemplateRegistryEntry] {
        let base = entries(for: source)
        let trimmedQuery = query.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmedQuery.isEmpty else {
            return base
        }

        return base.filter { entry in
            entry.name.localizedCaseInsensitiveContains(trimmedQuery) ||
            (entry.description?.localizedCaseInsensitiveContains(trimmedQuery) ?? false) ||
            (entry.sourceWorkspaceRef?.localizedCaseInsensitiveContains(trimmedQuery) ?? false) ||
            entry.templatePromotionState.localizedCaseInsensitiveContains(trimmedQuery)
        }
    }
}

public enum TemplateRegistrySourceFilter: String, CaseIterable, Identifiable, Codable {
    case all
    case builtIn = "built_in"
    case user

    public var id: String { rawValue }

    public var title: String {
        switch self {
        case .all:
            return "All"
        case .builtIn:
            return "Built-In"
        case .user:
            return "User"
        }
    }
}

public struct TemplateRegistryQuery: Sendable, Hashable, Codable {
    public var templatesDirectory: String?
    public var appDataDirectory: String?

    public init(templatesDirectory: String? = nil, appDataDirectory: String? = nil) {
        self.templatesDirectory = templatesDirectory
        self.appDataDirectory = appDataDirectory
    }

    public func merged(over defaults: TemplateRegistryQuery?) -> TemplateRegistryQuery? {
        let merged = TemplateRegistryQuery(
            templatesDirectory: templatesDirectory ?? defaults?.templatesDirectory,
            appDataDirectory: appDataDirectory ?? defaults?.appDataDirectory
        )
        guard merged.templatesDirectory != nil || merged.appDataDirectory != nil else {
            return nil
        }
        return merged
    }
}

public struct TemplateExportRequest: Sendable, Hashable, Codable {
    public var workspaceID: String
    public var databasePath: String?
    public var name: String
    public var description: String
    public var sourceAssetRef: String?
    public var sourceRevisionRef: String?
    public var sourceWorkspaceRef: String?
    public var templatePromotionState: String
    public var outputDirectory: String?
    public var targetUserTemplateLibrary: Bool

    public init(
        workspaceID: String,
        databasePath: String? = nil,
        name: String,
        description: String,
        sourceAssetRef: String? = nil,
        sourceRevisionRef: String? = nil,
        sourceWorkspaceRef: String? = nil,
        templatePromotionState: String = "candidate",
        outputDirectory: String? = nil,
        targetUserTemplateLibrary: Bool = false
    ) {
        self.workspaceID = workspaceID
        self.databasePath = databasePath
        self.name = name
        self.description = description
        self.sourceAssetRef = sourceAssetRef
        self.sourceRevisionRef = sourceRevisionRef
        self.sourceWorkspaceRef = sourceWorkspaceRef
        self.templatePromotionState = templatePromotionState
        self.outputDirectory = outputDirectory
        self.targetUserTemplateLibrary = targetUserTemplateLibrary
    }
}

public struct TemplateExportOperationResult: Sendable, Hashable, Codable {
    public var outputDir: String
    public var zipPath: String
    public var readmePath: String
    public var shareCardPath: String
    public var templateKind: String
    public var templatePromotionState: String?
    public var sourceWorkspaceRef: String?
    public var sourceAssetRef: String?
    public var sourceRevisionRef: String?
    public var narrativeRefs: [String]

    public init(
        outputDir: String,
        zipPath: String,
        readmePath: String,
        shareCardPath: String,
        templateKind: String,
        templatePromotionState: String?,
        sourceWorkspaceRef: String?,
        sourceAssetRef: String?,
        sourceRevisionRef: String?,
        narrativeRefs: [String]
    ) {
        self.outputDir = outputDir
        self.zipPath = zipPath
        self.readmePath = readmePath
        self.shareCardPath = shareCardPath
        self.templateKind = templateKind
        self.templatePromotionState = templatePromotionState
        self.sourceWorkspaceRef = sourceWorkspaceRef
        self.sourceAssetRef = sourceAssetRef
        self.sourceRevisionRef = sourceRevisionRef
        self.narrativeRefs = narrativeRefs
    }
}

public struct TemplateImportRequest: Sendable, Hashable, Codable {
    public var zipPath: String
    public var selectedContentTypes: [String]
    public var appDataDirectory: String?

    public init(
        zipPath: String,
        selectedContentTypes: [String] = [
            "workspace_layout",
            "env_metadata",
            "offline_assets",
            "snapshots_workspace",
            "snapshots_pane",
        ],
        appDataDirectory: String? = nil
    ) {
        self.zipPath = zipPath
        self.selectedContentTypes = selectedContentTypes
        self.appDataDirectory = appDataDirectory
    }
}

public enum TemplateImportPreset: String, CaseIterable, Identifiable, Codable {
    case full
    case workspaceOnly = "workspace_only"
    case envOnly = "env_only"

    public var id: String { rawValue }

    public var title: String {
        switch self {
        case .full:
            return "Full"
        case .workspaceOnly:
            return "Workspace Only"
        case .envOnly:
            return "Env Only"
        }
    }

    public var selectedContentTypes: [String] {
        switch self {
        case .full:
            return [
                "workspace_layout",
                "env_metadata",
                "offline_assets",
                "snapshots_workspace",
                "snapshots_pane",
            ]
        case .workspaceOnly:
            return ["workspace_layout"]
        case .envOnly:
            return ["env_metadata"]
        }
    }
}

public struct TemplateImportOperationResult: Sendable, Hashable, Codable {
    public var workspaceID: String
    public var workspaceRoot: String
    public var importedContentTypes: [String]
    public var sourceWorkspaceRef: String?
    public var sourceAssetRef: String?
    public var sourceRevisionRef: String?
    public var templatePromotionState: String?
    public var narrativeRefs: [String]
    public var readmeRef: String?
    public var shareCardRef: String?
    public var readmePath: String?
    public var shareCardPath: String?

    public init(
        workspaceID: String,
        workspaceRoot: String,
        importedContentTypes: [String],
        sourceWorkspaceRef: String?,
        sourceAssetRef: String?,
        sourceRevisionRef: String?,
        templatePromotionState: String?,
        narrativeRefs: [String],
        readmeRef: String?,
        shareCardRef: String?,
        readmePath: String?,
        shareCardPath: String?
    ) {
        self.workspaceID = workspaceID
        self.workspaceRoot = workspaceRoot
        self.importedContentTypes = importedContentTypes
        self.sourceWorkspaceRef = sourceWorkspaceRef
        self.sourceAssetRef = sourceAssetRef
        self.sourceRevisionRef = sourceRevisionRef
        self.templatePromotionState = templatePromotionState
        self.narrativeRefs = narrativeRefs
        self.readmeRef = readmeRef
        self.shareCardRef = shareCardRef
        self.readmePath = readmePath
        self.shareCardPath = shareCardPath
    }
}
