import KernelBridge
import Observation
import SwiftUI
import WebContent

public struct ShellPanelsDeck: View {
    @Bindable private var state: ShellSurfaceState
    private var workspace: WorkspaceGraphSnapshot
    private var capabilityCount: Int
    private var events: [KernelEnvelope]
    private var providerNames: [String]
    private var bridgeDiagnostics: BridgeDiagnosticsDescriptor?
    private var templates: TemplateRegistryCatalog
    private var lastTemplateExport: TemplateExportOperationResult?
    private var lastTemplateImport: TemplateImportOperationResult?
    private var onRefreshTemplates: () -> Void
    private var onExportCurrentWorkspace: () -> Void
    private var onImportTemplate: (TemplateRegistryEntry) -> Void

    public init(
        state: ShellSurfaceState,
        workspace: WorkspaceGraphSnapshot,
        capabilityCount: Int,
        events: [KernelEnvelope],
        providerNames: [String],
        bridgeDiagnostics: BridgeDiagnosticsDescriptor? = nil,
        templates: TemplateRegistryCatalog,
        lastTemplateExport: TemplateExportOperationResult?,
        lastTemplateImport: TemplateImportOperationResult?,
        onRefreshTemplates: @escaping () -> Void,
        onExportCurrentWorkspace: @escaping () -> Void,
        onImportTemplate: @escaping (TemplateRegistryEntry) -> Void
    ) {
        self.state = state
        self.workspace = workspace
        self.capabilityCount = capabilityCount
        self.events = events
        self.providerNames = providerNames
        self.bridgeDiagnostics = bridgeDiagnostics
        self.templates = templates
        self.lastTemplateExport = lastTemplateExport
        self.lastTemplateImport = lastTemplateImport
        self.onRefreshTemplates = onRefreshTemplates
        self.onExportCurrentWorkspace = onExportCurrentWorkspace
        self.onImportTemplate = onImportTemplate
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 12) {
                Picker("Panel", selection: $state.activeBottomPanel) {
                    ForEach(ShellBottomPanel.allCases) { panel in
                        Text(panel.title)
                            .tag(panel)
                    }
                }
                .pickerStyle(.segmented)

                Spacer(minLength: 12)

                Button {
                    state.isBottomPanelVisible = false
                } label: {
                    Label("Hide Panel", systemImage: "chevron.down")
                }
                .buttonStyle(.borderless)
            }

            switch state.activeBottomPanel {
            case .overview:
                OverviewPanelSurface(
                    summary: ShellOverviewSummary(
                        workspace: workspace,
                        capabilityCount: capabilityCount,
                        templates: templates,
                        events: events
                    ),
                    activeBottomPanel: state.activeBottomPanel
                )
            case .run:
                RunPanelSurface(
                    state: state,
                    providerNames: providerNames,
                    events: events
                )
            case .audit:
                AuditPanelSurface(state: state, events: events)
            case .templates:
                TemplatePanelSurface(
                    state: state,
                    catalog: templates,
                    lastExport: lastTemplateExport,
                    lastImport: lastTemplateImport,
                    onRefreshTemplates: onRefreshTemplates,
                    onExportCurrentWorkspace: onExportCurrentWorkspace,
                    onImportTemplate: onImportTemplate
                )
            case .diagnostics:
                DiagnosticsPanelSurface(
                    summary: diagnosticsSummary,
                    activeBottomPanel: state.activeBottomPanel
                )
            }
        }
        .padding()
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var diagnosticsSummary: ShellDiagnosticsSummary {
        ShellDiagnosticsSummary(
            overview: ShellOverviewSummary(
                workspace: workspace,
                capabilityCount: capabilityCount,
                templates: templates,
                events: events
            ),
            providerNames: providerNames,
            fetchRuntimeSummary: "Available provider inventory is shown here. Open the Diagnostics window for transport-root detail.",
            bridgeRuntimeSummaryLines: [
                "Workspace DB: Open the Diagnostics window for process transport root detail",
                "Template registry roots: templates=Open the Diagnostics window for discovery roots, appdata=Open the Diagnostics window for app data roots",
            ],
            bridgeDiagnostics: bridgeDiagnostics
        )
    }
}

public struct RunPanelSurface: View {
    @Bindable private var state: ShellSurfaceState
    public var providerNames: [String]
    public var events: [KernelEnvelope]

    public init(
        state: ShellSurfaceState,
        providerNames: [String],
        events: [KernelEnvelope]
    ) {
        self.state = state
        self.providerNames = providerNames
        self.events = events
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Run Panel")
                .font(.headline)
            Text("This surface will project run state, fetch state, and provider execution state without becoming a second runtime authority.")
                .foregroundStyle(.secondary)

            Picker("Activity Scope", selection: $state.runActivityScope) {
                ForEach(KernelEventScope.allCases) { scope in
                    Text(scope.title)
                        .tag(scope)
                }
            }
            .pickerStyle(.segmented)

            GroupBox("Recent Bridge Activity") {
                if recentEvents.isEmpty {
                    ContentUnavailableView(
                        "No Recent Activity",
                        systemImage: "waveform.path.ecg",
                        description: Text("Bridge-backed runtime actions and errors will appear here as the shell observes them.")
                    )
                    .frame(maxWidth: .infinity)
                } else {
                    VStack(alignment: .leading, spacing: 8) {
                        ForEach(Array(recentEvents.enumerated()), id: \.offset) { _, event in
                            KernelEventPresentationRow(presentation: event)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }

            GroupBox("Runtime Summary") {
                VStack(alignment: .leading, spacing: 8) {
                    LabeledContent("Providers", value: "\(providerNames.count)")
                    LabeledContent("Provider IDs", value: providerNames.joined(separator: ", "))
                    LabeledContent("Acknowledged events", value: "\(activitySummary.acknowledgedEventCount)")
                    LabeledContent("Visible scope", value: state.runActivityScope.title)
                    if let latestEvent = activitySummary.latestEvent {
                        LabeledContent("Latest action", value: latestEvent.title)
                        if let correlationID = latestEvent.correlationID {
                            LabeledContent("Correlation", value: correlationID)
                        }
                        if let detail = latestEvent.detail {
                            LabeledContent("Context", value: detail)
                        }
                    } else {
                        LabeledContent("Latest action", value: "No bridged activity yet")
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
            }
        }
    }

    private var recentEvents: [KernelEventPresentation] {
        KernelEventPresentation.filteredEvents(
            from: events,
            scope: state.runActivityScope,
            limit: 3
        )
    }

    private var activitySummary: KernelActivitySummary {
        KernelActivitySummary(events: events, scope: state.runActivityScope)
    }
}

public struct AuditPanelSurface: View {
    @Bindable private var state: ShellSurfaceState
    public var events: [KernelEnvelope]

    public init(state: ShellSurfaceState, events: [KernelEnvelope]) {
        self.state = state
        self.events = events
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Audit Panel")
                .font(.headline)

            Picker("Audit Filter", selection: $state.auditScope) {
                ForEach(KernelEventScope.allCases) { scope in
                    Text(scope.title)
                        .tag(scope)
                }
            }
            .pickerStyle(.segmented)

            GroupBox("Event Summary") {
                VStack(alignment: .leading, spacing: 8) {
                    LabeledContent("Visible events", value: "\(filteredEvents.count)")
                    LabeledContent("Latest event", value: filteredEvents.first?.title ?? "No matching events")
                    if let latestEvent = filteredEvents.first, let detail = latestEvent.detail {
                        LabeledContent("Latest context", value: detail)
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
            }

            if filteredEvents.isEmpty {
                ContentUnavailableView(
                    "No Matching Activity",
                    systemImage: "line.3.horizontal.decrease.circle",
                    description: Text("Adjust the audit filter or wait for the bridge to emit more activity.")
                )
                .frame(maxWidth: .infinity)
            } else {
                List(Array(filteredEvents.enumerated()), id: \.offset) { _, event in
                    KernelEventPresentationRow(presentation: event)
                }
                .listStyle(.inset)
            }
        }
    }

    private var filteredEvents: [KernelEventPresentation] {
        KernelEventPresentation.filteredEvents(from: events, scope: state.auditScope, limit: 6)
    }
}

public struct KernelEventPresentationRow: View {
    var presentation: KernelEventPresentation

    public init(presentation: KernelEventPresentation) {
        self.presentation = presentation
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(presentation.title)
            Text(presentation.subtitle)
                .font(.caption)
                .foregroundStyle(.secondary)
            if let detail = presentation.detail {
                Text(detail)
                    .font(.caption2)
                    .foregroundStyle(.tertiary)
            }
        }
    }
}

public struct TemplatePanelSurface: View {
    @Bindable private var state: ShellSurfaceState
    public var catalog: TemplateRegistryCatalog
    public var lastExport: TemplateExportOperationResult?
    public var lastImport: TemplateImportOperationResult?
    public var onRefreshTemplates: () -> Void
    public var onExportCurrentWorkspace: () -> Void
    public var onImportTemplate: (TemplateRegistryEntry) -> Void

    public init(
        state: ShellSurfaceState,
        catalog: TemplateRegistryCatalog,
        lastExport: TemplateExportOperationResult?,
        lastImport: TemplateImportOperationResult?,
        onRefreshTemplates: @escaping () -> Void,
        onExportCurrentWorkspace: @escaping () -> Void,
        onImportTemplate: @escaping (TemplateRegistryEntry) -> Void
    ) {
        self.state = state
        self.catalog = catalog
        self.lastExport = lastExport
        self.lastImport = lastImport
        self.onRefreshTemplates = onRefreshTemplates
        self.onExportCurrentWorkspace = onExportCurrentWorkspace
        self.onImportTemplate = onImportTemplate
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            HStack {
                Button("Refresh Templates") {
                    state.selectedTemplateID = nil
                    onRefreshTemplates()
                }
                Button("Export Current Workspace") {
                    onExportCurrentWorkspace()
                }
                if let lastExport {
                    Text(lastExport.zipPath)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                        .textSelection(.enabled)
                }
            }

            Picker("Import Preset", selection: $state.templateImportPreset) {
                ForEach(TemplateImportPreset.allCases) { preset in
                    Text(preset.title)
                        .tag(preset)
                }
            }
            .pickerStyle(.segmented)

            TextField("Filter templates", text: $state.templateQuery)
                .textFieldStyle(.roundedBorder)

            Picker("Template Source", selection: $state.templateSourceFilter) {
                ForEach(TemplateRegistrySourceFilter.allCases) { filter in
                    Text(filter.title)
                        .tag(filter)
                }
            }
            .pickerStyle(.segmented)

            HSplitView {
            templateColumn(title: "Templates", entries: filteredTemplates)
            templateDetailPane
            }
        }
    }

    @ViewBuilder
    private func templateColumn(title: String, entries: [TemplateRegistryEntry]) -> some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Template Panel")
                .font(.headline)
            Text("Structured template registry entries are shown here without parsing README Markdown for machine fields.")
                .foregroundStyle(.secondary)

            Text(title)
                .font(.subheadline.weight(.semibold))

            if entries.isEmpty {
                Text("No entries.")
                    .foregroundStyle(.secondary)
            } else {
                List(entries, selection: $state.selectedTemplateID) { entry in
                    Button {
                        state.selectedTemplateID = entry.id
                    } label: {
                        TemplateListRow(entry: entry)
                    }
                    .buttonStyle(.plain)
                    .tag(entry.id)
                }
                .listStyle(.inset)
            }
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
    }

    private var filteredTemplates: [TemplateRegistryEntry] {
        catalog.filteredEntries(query: state.templateQuery, source: state.templateSourceFilter)
    }

    @ViewBuilder
    private var templateDetailPane: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Template Detail")
                .font(.headline)
            if let selectedTemplate {
                HStack {
                    Button("Import Selected Template") {
                        onImportTemplate(selectedTemplate)
                    }
                    .buttonStyle(.borderedProminent)
                    Spacer()
                }

                GroupBox("Machine Metadata") {
                    VStack(alignment: .leading, spacing: 6) {
                        detailRow("Template kind", selectedTemplate.templateKind)
                        detailRow("Promotion", selectedTemplate.templatePromotionState)
                        detailRow("Source workspace", selectedTemplate.sourceWorkspaceRef ?? "n/a")
                        detailRow("Source asset", selectedTemplate.sourceAssetRef ?? "n/a")
                        detailRow("Source revision", selectedTemplate.sourceRevisionRef ?? "n/a")
                        detailRow("Included", includedSummary(for: selectedTemplate))
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Structured Exchange") {
                    VStack(alignment: .leading, spacing: 6) {
                        detailRow("Zip path", selectedTemplate.zipPath)
                        detailRow("Folder path", selectedTemplate.folderPath)
                        detailRow("Readme path", selectedTemplate.readmePath ?? "n/a")
                        detailRow("Share card path", selectedTemplate.shareCardPath ?? "n/a")
                        detailRow("Source", selectedTemplate.source)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Narrative Layer") {
                    VStack(alignment: .leading, spacing: 6) {
                        if let description = selectedTemplate.description {
                            Text(description)
                        } else {
                            Text("No description.")
                                .foregroundStyle(.secondary)
                        }
                        detailRow("Narrative refs", selectedTemplate.narrativeRefs.joined(separator: ", "))
                        TemplateNarrativePreview(readmePath: selectedTemplate.readmePath)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                if let lastExport {
                    GroupBox("Last Export") {
                        VStack(alignment: .leading, spacing: 6) {
                            detailRow("Template kind", lastExport.templateKind)
                            detailRow("Promotion", lastExport.templatePromotionState ?? "n/a")
                            detailRow("Zip path", lastExport.zipPath)
                            detailRow("Output dir", lastExport.outputDir)
                            detailRow("Narrative refs", lastExport.narrativeRefs.joined(separator: ", "))
                            TemplateNarrativePreview(readmePath: lastExport.readmePath)
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }

                if let lastImport {
                    GroupBox("Last Import") {
                        VStack(alignment: .leading, spacing: 6) {
                            detailRow("Workspace ID", lastImport.workspaceID)
                            detailRow("Workspace root", lastImport.workspaceRoot)
                            detailRow("Promotion", lastImport.templatePromotionState ?? "n/a")
                            detailRow("Imported types", lastImport.importedContentTypes.joined(separator: ", "))
                            detailRow("Narrative refs", lastImport.narrativeRefs.joined(separator: ", "))
                            TemplateNarrativePreview(readmePath: lastImport.readmePath)
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
            } else {
                Text("Select a template entry to inspect its machine metadata, structured exchange fields, and narrative refs separately.")
                    .foregroundStyle(.secondary)
            }
            Spacer()
        }
        .frame(minWidth: 320, maxWidth: .infinity, alignment: .topLeading)
    }

    private var selectedTemplate: TemplateRegistryEntry? {
        catalog.allEntries.first { $0.id == state.selectedTemplateID }
    }

    private func includedSummary(for entry: TemplateRegistryEntry) -> String {
        let flags = [
            entry.included.urls ? "urls" : nil,
            entry.included.scroll ? "scroll" : nil,
            entry.included.screenshot ? "screenshot" : nil,
            entry.included.mhtml ? "mhtml" : nil,
        ].compactMap { $0 }
        return flags.isEmpty ? "none" : flags.joined(separator: ", ")
    }

    @ViewBuilder
    private func detailRow(_ title: String, _ value: String) -> some View {
        VStack(alignment: .leading, spacing: 2) {
            Text(title)
                .font(.caption)
                .foregroundStyle(.secondary)
            Text(value)
                .textSelection(.enabled)
        }
    }
}

private struct TemplateListRow: View {
    var entry: TemplateRegistryEntry

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            HStack {
                Text(entry.name)
                Spacer()
                Text(entry.templatePromotionState)
                    .font(.caption)
                    .foregroundStyle(.secondary)
            }
            if let description = entry.description {
                Text(description)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(2)
            }
            Text(entry.sourceWorkspaceRef ?? "n/a")
                .font(.caption2)
                .foregroundStyle(.secondary)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

private struct TemplateNarrativePreview: View {
    var readmePath: String?

    @State private var narrativePreview = "No narrative preview loaded."

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            Text("Narrative preview")
                .font(.caption)
                .foregroundStyle(.secondary)
            ScrollView {
                Text(narrativePreview)
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .textSelection(.enabled)
            }
            .frame(minHeight: 110, maxHeight: 150)
        }
        .task(id: readmePath) {
            narrativePreview = await loadNarrativePreview()
        }
    }

    private func loadNarrativePreview() async -> String {
        guard let readmePath, !readmePath.isEmpty else {
            return "No README_share.md reference."
        }

        let fileURL = URL(fileURLWithPath: readmePath)
        do {
            let content = try String(contentsOf: fileURL, encoding: .utf8)
            return content
                .split(separator: "\n")
                .prefix(10)
                .joined(separator: "\n")
        } catch {
            return "Unable to load narrative preview from \(readmePath)."
        }
    }
}

public struct SettingsPanelSurface: View {
    public var providerNames: [String]
    public var fetchRuntimeSummary: String
    public var bridgeRuntimeSummaryLines: [String]

    public init(
        providerNames: [String],
        fetchRuntimeSummary: String,
        bridgeRuntimeSummaryLines: [String]
    ) {
        self.providerNames = providerNames
        self.fetchRuntimeSummary = fetchRuntimeSummary
        self.bridgeRuntimeSummaryLines = bridgeRuntimeSummaryLines
    }

    public var body: some View {
        Form {
            Section("Shell") {
                Text("SwiftUI owns scenes, menus, and settings.")
                Text("AppKit owns the graph canvas bridge.")
            }

            Section("Fetch Runtime") {
                Text(fetchRuntimeSummary)
            }

            Section("Bridge Runtime Roots") {
                ForEach(bridgeRuntimeSummaryLines, id: \.self) { line in
                    Text(line)
                }
            }

            Section("LLM Runtime") {
                Text(providerNames.joined(separator: ", "))
            }

            Section("Web Content") {
                Text("WKWebView remains auxiliary only.")
            }
        }
        .padding()
        .frame(minWidth: 420, minHeight: 280)
    }
}
