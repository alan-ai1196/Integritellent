import KernelBridge
import Observation
import SwiftUI

private enum ShellAuxiliaryWindow: String, CaseIterable, Identifiable {
    case overview = "window.open.overview"
    case activity = "window.open.activity"
    case diagnostics = "window.open.diagnostics"

    var id: String { rawValue }

    var title: String {
        switch self {
        case .overview:
            return "Overview"
        case .activity:
            return "Activity"
        case .diagnostics:
            return "Diagnostics"
        }
    }

    var commandItem: ShellCommandItem {
        switch self {
        case .overview:
            return ShellCommandItem(
                id: rawValue,
                title: "Open Overview Window",
                subtitle: "Open the auxiliary overview summary window."
            )
        case .activity:
            return ShellCommandItem(
                id: rawValue,
                title: "Open Activity Window",
                subtitle: "Open the auxiliary runtime activity window."
            )
        case .diagnostics:
            return ShellCommandItem(
                id: rawValue,
                title: "Open Diagnostics Window",
                subtitle: "Open the auxiliary diagnostics utility window."
            )
        }
    }

    var systemImage: String {
        switch self {
        case .overview:
            return "square.grid.2x2"
        case .activity:
            return "waveform.path.ecg"
        case .diagnostics:
            return "stethoscope"
        }
    }
}

public struct ShellCommandItem: Identifiable, Hashable {
    public var id: String
    public var title: String
    public var subtitle: String

    public init(id: String, title: String, subtitle: String) {
        self.id = id
        self.title = title
        self.subtitle = subtitle
    }
}

public enum ShellCommandCatalog {
    public static func items(capabilities: [CapabilityDescriptor]) -> [ShellCommandItem] {
        ShellAuxiliaryWindow.allCases.map(\.commandItem) +
        ShellBottomPanel.allCases.map { panel in
            ShellCommandItem(
                id: panel.commandID,
                title: "Show \(panel.title) Panel",
                subtitle: panelSubtitle(for: panel)
            )
        } + [
            ShellCommandItem(id: "workspace.refresh", title: "Refresh Workspace", subtitle: "Re-query the world graph projection."),
            ShellCommandItem(id: "template.refresh.registry", title: "Refresh Template Registry", subtitle: "Reload the structured template registry through the bridge."),
            ShellCommandItem(id: "template.export.current", title: "Export Current Workspace Template", subtitle: "Export the current workspace as a template release projection."),
            ShellCommandItem(id: "template.import.selected", title: "Import Selected Template", subtitle: "Import the currently selected template entry into a workspace."),
            ShellCommandItem(id: "node.create.sample", title: "Create Sample Node", subtitle: "Dispatch a real world.action.apply node.create command."),
            ShellCommandItem(id: "edge.create.sample", title: "Create Sample Edge", subtitle: "Dispatch a real world.action.apply edge.create command between visible nodes."),
            ShellCommandItem(id: "edge.update.sample", title: "Update Sample Edge", subtitle: "Dispatch a real world.action.apply edge.update command against the latest edge."),
            ShellCommandItem(id: "edge.delete.sample", title: "Delete Sample Edge", subtitle: "Dispatch a real world.action.apply edge.delete command against the latest edge."),
            ShellCommandItem(id: "canvas.focus", title: "Focus Graph Canvas", subtitle: "Bring keyboard focus back to the AppKit canvas."),
            ShellCommandItem(id: "settings.open", title: "Open Settings", subtitle: "Route into the SwiftUI settings scene."),
        ] + capabilities.map {
            ShellCommandItem(
                id: $0.id,
                title: $0.name,
                subtitle: $0.summary
            )
        }
    }

    private static func panelSubtitle(for panel: ShellBottomPanel) -> String {
        switch panel {
        case .overview:
            return "Show the workspace overview summary in the bounded bottom-panel deck."
        case .run:
            return "Show recent runtime activity and provider summaries in the bottom-panel deck."
        case .audit:
            return "Show filtered bridge and world-action activity in the bottom-panel deck."
        case .templates:
            return "Show the structured template registry and import/export tools in the bottom-panel deck."
        case .diagnostics:
            return "Show bridge roots, providers, and diagnostics summaries in the bottom-panel deck."
        }
    }
}

public struct CommandPaletteSurface: View {
    @Bindable private var state: ShellSurfaceState
    private var capabilities: [CapabilityDescriptor]
    private var onSubmit: (ShellCommandItem) -> Void

    public init(
        state: ShellSurfaceState,
        capabilities: [CapabilityDescriptor],
        onSubmit: @escaping (ShellCommandItem) -> Void
    ) {
        self.state = state
        self.capabilities = capabilities
        self.onSubmit = onSubmit
    }

    public var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Command Palette")
                .font(.headline)

            TextField("Search commands", text: $state.commandQuery)
                .textFieldStyle(.roundedBorder)

            GroupBox("Auxiliary Windows") {
                ControlGroup {
                    ForEach(ShellAuxiliaryWindow.allCases) { window in
                        Button {
                            submit(window.commandItem)
                        } label: {
                            Label(window.title, systemImage: window.systemImage)
                        }
                    }
                }
                .controlSize(.small)
                .frame(maxWidth: .infinity, alignment: .leading)
            }

            GroupBox("Bottom Panels") {
                ControlGroup {
                    ForEach(ShellBottomPanel.allCases) { panel in
                        Button {
                            submit(
                                ShellCommandItem(
                                    id: panel.commandID,
                                    title: "Show \(panel.title) Panel",
                                    subtitle: "Route the main shell deck to the \(panel.title.lowercased()) surface."
                                )
                            )
                        } label: {
                            Label(panel.title, systemImage: panel.systemImage)
                        }
                    }
                }
                .controlSize(.small)
                .frame(maxWidth: .infinity, alignment: .leading)
            }

            List(filteredCommands, selection: $state.selectedCommandID) { command in
                Button {
                    submit(command)
                } label: {
                    VStack(alignment: .leading, spacing: 3) {
                        Text(command.title)
                        Text(command.subtitle)
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
                .buttonStyle(.plain)
                .tag(command.id)
            }
            .listStyle(.sidebar)
        }
        .padding()
    }

    private var filteredCommands: [ShellCommandItem] {
        let allCommands = ShellCommandCatalog.items(capabilities: capabilities)

        let query = state.commandQuery.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !query.isEmpty else { return allCommands }
        return allCommands.filter {
            $0.title.localizedCaseInsensitiveContains(query) ||
            $0.subtitle.localizedCaseInsensitiveContains(query)
        }
    }

    private func submit(_ command: ShellCommandItem) {
        state.selectedCommandID = command.id
        onSubmit(command)
    }
}
