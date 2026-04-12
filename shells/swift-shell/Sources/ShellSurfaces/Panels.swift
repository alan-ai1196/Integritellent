import KernelBridge
import Observation
import SwiftUI
import WebContent

public struct ShellPanelsDeck: View {
    @Bindable private var state: ShellSurfaceState
    private var events: [KernelEnvelope]
    private var providerNames: [String]
    private var templates: TemplateRegistryCatalog

    public init(
        state: ShellSurfaceState,
        events: [KernelEnvelope],
        providerNames: [String],
        templates: TemplateRegistryCatalog
    ) {
        self.state = state
        self.events = events
        self.providerNames = providerNames
        self.templates = templates
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Picker("Panel", selection: $state.activeBottomPanel) {
                ForEach(ShellBottomPanel.allCases) { panel in
                    Text(panel.rawValue.capitalized)
                        .tag(panel)
                }
            }
            .pickerStyle(.segmented)

            switch state.activeBottomPanel {
            case .run:
                RunPanelSurface(providerNames: providerNames)
            case .audit:
                AuditPanelSurface(events: events)
            case .templates:
                TemplatePanelSurface(catalog: templates)
            }
        }
        .padding()
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }
}

public struct RunPanelSurface: View {
    public var providerNames: [String]

    public init(providerNames: [String]) {
        self.providerNames = providerNames
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Run Panel")
                .font(.headline)
            Text("This surface will project run state, fetch state, and provider execution state without becoming a second runtime authority.")
                .foregroundStyle(.secondary)
            Text("Registered LLM providers: \(providerNames.joined(separator: ", "))")
                .font(.subheadline)
        }
    }
}

public struct AuditPanelSurface: View {
    public var events: [KernelEnvelope]

    public init(events: [KernelEnvelope]) {
        self.events = events
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Audit Panel")
                .font(.headline)

            if events.isEmpty {
                Text("No bridged events yet.")
                    .foregroundStyle(.secondary)
            } else {
                List(events.prefix(6), id: \.messageID) { event in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(event.messageName)
                        Text(event.kind.rawValue)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                }
                .listStyle(.inset)
            }
        }
    }
}

public struct TemplatePanelSurface: View {
    public var catalog: TemplateRegistryCatalog

    public init(catalog: TemplateRegistryCatalog) {
        self.catalog = catalog
    }

    public var body: some View {
        HStack(alignment: .top, spacing: 16) {
            templateColumn(title: "Built-In", entries: catalog.builtIn)
            templateColumn(title: "User", entries: catalog.user)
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
                List(entries) { entry in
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
                        }
                        Text("Source workspace: \(entry.sourceWorkspaceRef ?? "n/a")")
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                        Text("Narrative refs: \(entry.narrativeRefs.joined(separator: ", "))")
                            .font(.caption2)
                            .foregroundStyle(.secondary)
                    }
                }
                .listStyle(.inset)
            }
        }
        .frame(maxWidth: .infinity, alignment: .topLeading)
    }
}

public struct SettingsPanelSurface: View {
    public var providerNames: [String]
    public var fetchRuntimeSummary: String

    public init(providerNames: [String], fetchRuntimeSummary: String) {
        self.providerNames = providerNames
        self.fetchRuntimeSummary = fetchRuntimeSummary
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
