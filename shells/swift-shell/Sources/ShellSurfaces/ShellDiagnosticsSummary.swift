import Foundation
import KernelBridge

public struct ShellDiagnosticsSummary: Sendable, Hashable {
    public struct RuntimeRootRow: Sendable, Hashable, Identifiable {
        public var title: String
        public var value: String

        public var id: String { title }

        public init(title: String, value: String) {
            self.title = title
            self.value = value
        }
    }

    public var overview: ShellOverviewSummary?
    public var providerNames: [String]
    public var fetchRuntimeSummary: String
    public var bridgeRuntimeSummaryLines: [String]
    private var fallbackRecentAcknowledgedEvents: [KernelEventPresentation]
    private var fallbackRecentBridgeErrors: [KernelEventPresentation]

    public init(
        overview: ShellOverviewSummary? = nil,
        providerNames: [String],
        fetchRuntimeSummary: String,
        bridgeRuntimeSummaryLines: [String]
    ) {
        self.overview = overview
        self.providerNames = providerNames
        self.fetchRuntimeSummary = fetchRuntimeSummary
        self.bridgeRuntimeSummaryLines = bridgeRuntimeSummaryLines
        fallbackRecentAcknowledgedEvents = []
        fallbackRecentBridgeErrors = []
    }

    public init(
        fetchRuntimeSummary: String,
        providerNames: [String],
        bridgeRuntimeConfiguration: ProcessTransportConfiguration,
        capabilityCount: Int,
        templates: TemplateRegistryCatalog,
        events: [KernelEnvelope]
    ) {
        self.init(
            overview: ShellOverviewSummary(
                workspace: WorkspaceGraphSnapshot(
                    workspaceID: "diagnostics",
                    workspaceTitle: "Diagnostics",
                    nodes: [],
                    edges: []
                ),
                capabilityCount: capabilityCount,
                templates: templates,
                events: events
            ),
            providerNames: providerNames,
            fetchRuntimeSummary: fetchRuntimeSummary,
            bridgeRuntimeSummaryLines: [
                "Workspace DB: \(bridgeRuntimeConfiguration.effectiveWorkspaceDatabasePath ?? "default runtime path")",
                "Template registry roots: templates=\(bridgeRuntimeConfiguration.templatesDirectory ?? "default discovery"), appdata=\(bridgeRuntimeConfiguration.appDataDirectory ?? "default appdata")",
            ]
        )
        fallbackRecentAcknowledgedEvents = KernelEventPresentation.recentAcknowledgedEvents(from: events, limit: 4)
        fallbackRecentBridgeErrors = KernelEventPresentation.filteredEvents(from: events, scope: .bridgeErrors, limit: 3)
    }

    public var providerSummary: String {
        providerNames.isEmpty ? "No configured providers" : providerNames.joined(separator: ", ")
    }

    public var runtimeRootRows: [RuntimeRootRow] {
        bridgeRuntimeSummaryLines.compactMap(RuntimeRootRow.init(summaryLine:))
    }

    public var workspaceDatabasePath: String {
        runtimeValue(for: "Workspace DB", fallback: "default runtime path")
    }

    public var templatesDirectoryPath: String {
        templateRegistryRoots["templates"] ?? "default discovery"
    }

    public var appDataDirectoryPath: String {
        templateRegistryRoots["appdata"] ?? "default appdata"
    }

    public var capabilityCount: Int {
        overview?.capabilityCount ?? 0
    }

    public var builtInTemplateCount: Int {
        overview?.builtInTemplateCount ?? 0
    }

    public var userTemplateCount: Int {
        overview?.userTemplateCount ?? 0
    }

    public var totalTemplateCount: Int {
        builtInTemplateCount + userTemplateCount
    }

    public var activitySummary: KernelActivitySummary {
        overview?.activitySummary ?? KernelActivitySummary(events: [])
    }

    public var activityBreakdown: KernelActivityBreakdown {
        overview?.activityBreakdown ?? KernelActivityBreakdown(events: [])
    }

    public var recentAcknowledgedEvents: [KernelEventPresentation] {
        if overview != nil {
            return activitySummary.latestEvent.map { [$0] } ?? []
        }
        return fallbackRecentAcknowledgedEvents
    }

    public var recentBridgeErrors: [KernelEventPresentation] {
        if overview != nil {
            return activityBreakdown.latestBridgeError.map { [$0] } ?? []
        }
        return fallbackRecentBridgeErrors
    }

    private var templateRegistryRoots: [String: String] {
        let combinedValue = runtimeValue(
            for: "Template registry roots",
            fallback: "templates=default discovery, appdata=default appdata"
        )

        var values: [String: String] = [:]
        for component in combinedValue.split(separator: ",") {
            let pair = component.split(separator: "=", maxSplits: 1).map(String.init)
            guard pair.count == 2 else { continue }
            values[pair[0].trimmingCharacters(in: .whitespacesAndNewlines)] =
                pair[1].trimmingCharacters(in: .whitespacesAndNewlines)
        }
        return values
    }

    private func runtimeValue(for key: String, fallback: String) -> String {
        runtimeRootRows.first(where: { $0.title == key })?.value ?? fallback
    }
}

private extension ShellDiagnosticsSummary.RuntimeRootRow {
    init?(summaryLine: String) {
        let segments = summaryLine.split(separator: ":", maxSplits: 1, omittingEmptySubsequences: false)
        guard let titleSegment = segments.first else {
            return nil
        }

        let title = String(titleSegment).trimmingCharacters(in: .whitespacesAndNewlines)
        guard !title.isEmpty else {
            return nil
        }

        let rawValue = segments.count > 1 ? String(segments[1]) : "Unavailable"
        let value = rawValue.trimmingCharacters(in: .whitespacesAndNewlines)
        self.init(title: title, value: value.isEmpty ? "Unavailable" : value)
    }
}
