import KernelBridge
import SwiftUI

public struct OverviewPanelSurface: View {
    public var summary: ShellOverviewSummary

    public init(summary: ShellOverviewSummary) {
        self.summary = summary
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Overview")
                    .font(.headline)
                Text("A shell-wide summary over the shared graph, template, capability, and bridge activity projections.")
                    .foregroundStyle(.secondary)

                GroupBox("Workspace") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Title", value: summary.workspaceTitle)
                        LabeledContent("Nodes", value: "\(summary.nodeCount)")
                        LabeledContent("Edges", value: "\(summary.edgeCount)")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Contracts") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Capabilities", value: "\(summary.capabilityCount)")
                        LabeledContent("Built-in templates", value: "\(summary.builtInTemplateCount)")
                        LabeledContent("User templates", value: "\(summary.userTemplateCount)")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Bridge Activity") {
                    if let latest = summary.activitySummary.latestEvent {
                        VStack(alignment: .leading, spacing: 8) {
                            LabeledContent("Acknowledged events", value: "\(summary.activitySummary.acknowledgedEventCount)")
                            LabeledContent("Latest action", value: latest.title)
                            if let correlationID = latest.correlationID {
                                LabeledContent("Correlation", value: correlationID)
                            }
                            if let detail = latest.detail {
                                LabeledContent("Context", value: detail)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    } else {
                        ContentUnavailableView(
                            "No Runtime Activity",
                            systemImage: "bolt.horizontal.circle",
                            description: Text("Bridge-backed runtime actions will appear here once the shell observes them.")
                        )
                        .frame(maxWidth: .infinity)
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.vertical, 2)
        }
    }
}
