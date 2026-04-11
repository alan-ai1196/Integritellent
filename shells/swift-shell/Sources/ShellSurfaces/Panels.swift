import KernelBridge
import Observation
import SwiftUI
import WebContent

public struct ShellPanelsDeck: View {
    @Bindable private var state: ShellSurfaceState
    private var events: [KernelEnvelope]
    private var providerNames: [String]

    public init(
        state: ShellSurfaceState,
        events: [KernelEnvelope],
        providerNames: [String]
    ) {
        self.state = state
        self.events = events
        self.providerNames = providerNames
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
                TemplatePanelSurface()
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
    public init() {}

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Template Panel")
                .font(.headline)
            Text("Template and preview surfaces live here as shell projections over shared template/share contracts.")
                .foregroundStyle(.secondary)
            PreviewSurfacePlaceholder()
        }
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
