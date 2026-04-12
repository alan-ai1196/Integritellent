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

            List(filteredCommands, selection: $state.selectedCommandID) { command in
                Button {
                    state.selectedCommandID = command.id
                    onSubmit(command)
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
        let allCommands = [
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
}
