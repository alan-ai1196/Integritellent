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

    var windowID: String {
        switch self {
        case .overview:
            return "overview-window"
        case .activity:
            return "activity-window"
        case .diagnostics:
            return "diagnostics-window"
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

public struct CommandPaletteSurface: View {
    @Environment(\.openWindow) private var openWindow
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
                            openAuxiliaryWindow(window)
                        } label: {
                            Label(window.title, systemImage: window.systemImage)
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
        let allCommands = ShellAuxiliaryWindow.allCases.map(\.commandItem) + [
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

        let query = state.commandQuery.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !query.isEmpty else { return allCommands }
        return allCommands.filter {
            $0.title.localizedCaseInsensitiveContains(query) ||
            $0.subtitle.localizedCaseInsensitiveContains(query)
        }
    }

    private func submit(_ command: ShellCommandItem) {
        state.selectedCommandID = command.id
        if let window = ShellAuxiliaryWindow(rawValue: command.id) {
            openAuxiliaryWindow(window)
            return
        }
        onSubmit(command)
    }

    private func openAuxiliaryWindow(_ window: ShellAuxiliaryWindow) {
        state.selectedCommandID = window.rawValue
        openWindow(id: window.windowID)
    }
}
