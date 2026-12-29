import KernelBridge
import Observation
import SwiftUI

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
    public static var primaryItems: [ShellCommandItem] {
        [
            ShellCommandItem(id: "node.create.sample", title: "Create Node", subtitle: "Add the first editable card to the canvas."),
            ShellCommandItem(id: "edge.create.sample", title: "Create Edge", subtitle: "Connect two visible nodes when available."),
            ShellCommandItem(id: "panel.show.templates", title: "Templates", subtitle: "Open import/export tools."),
        ]
    }

    public static func items(capabilities: [CapabilityDescriptor]) -> [ShellCommandItem] {
        ShellAuxiliaryWindowDestination.allCases.map(\.commandItem) +
        ShellBottomPanel.allCases.map { panel in
            ShellCommandItem(
                id: panel.commandID,
                title: panel.commandTitle,
                subtitle: panel.commandSubtitle
            )
        } + [
            ShellCommandItem(id: "workspace.refresh", title: "Refresh Workspace", subtitle: "Re-query the world graph projection."),
            ShellCommandItem(id: "template.refresh.registry", title: "Refresh Template Registry", subtitle: "Reload the structured template registry through the bridge."),
            ShellCommandItem(id: "template.export.current", title: "Export Current Workspace Template", subtitle: "Export the current workspace as a template release projection."),
            ShellCommandItem(id: "template.import.selected", title: "Import Selected Template", subtitle: "Import the currently selected template entry into a workspace."),
            ShellCommandItem(id: "node.create.sample", title: "Create Sample Node", subtitle: "Dispatch a real world.action.apply node.create command."),
            ShellCommandItem(id: "node.duplicate.selected", title: "Duplicate Selected Node", subtitle: "Dispatch a bridge-backed node.create copied from the selected node descriptor."),
            ShellCommandItem(id: "node.update.selected", title: "Update Selected Node", subtitle: "Dispatch a real world.action.apply node.update command against the current shell selection."),
            ShellCommandItem(id: "node.delete.selected", title: "Delete Selected Node", subtitle: "Dispatch a real world.action.apply node.delete command against the current shell selection."),
            ShellCommandItem(id: "edge.create.sample", title: "Create Sample Edge", subtitle: "Dispatch a real world.action.apply edge.create command between visible nodes."),
            ShellCommandItem(id: "edge.duplicate.selected", title: "Duplicate Selected Edge", subtitle: "Dispatch a bridge-backed edge.create copied from the selected edge descriptor."),
            ShellCommandItem(id: "edge.update.selected", title: "Update Selected Edge", subtitle: "Dispatch a real world.action.apply edge.update command against the current shell edge selection."),
            ShellCommandItem(id: "edge.delete.selected", title: "Delete Selected Edge", subtitle: "Dispatch a real world.action.apply edge.delete command against the current shell edge selection."),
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
                .onSubmit {
                    submitFirstFilteredCommand()
                }

            VStack(alignment: .leading, spacing: 8) {
                Text("Start Here")
                    .font(.caption)
                    .fontWeight(.semibold)
                    .foregroundStyle(.secondary)

                VStack(spacing: 8) {
                    ForEach(ShellCommandCatalog.primaryItems) { command in
                        Button {
                            submit(command)
                        } label: {
                            HStack(spacing: 8) {
                                Image(systemName: primarySystemImage(for: command.id))
                                    .frame(width: 18)
                                VStack(alignment: .leading, spacing: 2) {
                                    Text(command.title)
                                        .font(.caption)
                                        .fontWeight(.semibold)
                                    Text(command.subtitle)
                                        .font(.caption2)
                                        .foregroundStyle(.secondary)
                                        .lineLimit(1)
                                }
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                        }
                        .buttonStyle(.bordered)
                    }
                }
            }

            GroupBox("Auxiliary Windows") {
                ControlGroup {
                    ForEach(ShellAuxiliaryWindowDestination.allCases) { window in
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
                                    title: panel.commandTitle,
                                    subtitle: panel.commandSubtitle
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
                VStack(alignment: .leading, spacing: 3) {
                    Text(command.title)
                    Text(command.subtitle)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(Rectangle())
                .onTapGesture {
                    submit(command)
                }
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

    private func submitFirstFilteredCommand() {
        guard let command = filteredCommands.first else {
            return
        }

        submit(command)
    }

    private func primarySystemImage(for commandID: String) -> String {
        switch commandID {
        case "node.create.sample":
            return "plus.square"
        case "edge.create.sample":
            return "point.3.connected.trianglepath.dotted"
        case "panel.show.templates":
            return "square.stack.3d.up"
        default:
            return "command"
        }
    }
}
