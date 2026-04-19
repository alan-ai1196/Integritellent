import KernelBridge
import SwiftUI

public struct OverviewPanelSurface: View {
    public var summary: ShellOverviewSummary
    public var activeBottomPanel: ShellBottomPanel?

    public init(summary: ShellOverviewSummary, activeBottomPanel: ShellBottomPanel? = nil) {
        self.summary = summary
        self.activeBottomPanel = activeBottomPanel
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Overview")
                    .font(.headline)
                Text("A shell-wide summary over the shared graph, template, capability, and bridge activity projections.")
                    .foregroundStyle(.secondary)

                ShellUtilityDestinationsGroup(
                    activeBottomPanel: activeBottomPanel,
                    message: "Switch the main utility deck or open the detached Overview, Activity, or Diagnostics windows without creating a second route model."
                )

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

                GroupBox("Activity Breakdown") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("World actions", value: "\(summary.activityBreakdown.worldActionCount)")
                        LabeledContent("Node activity", value: "\(summary.activityBreakdown.nodeActivityCount)")
                        LabeledContent("Edge activity", value: "\(summary.activityBreakdown.edgeActivityCount)")
                        LabeledContent("Bridge errors", value: "\(summary.activityBreakdown.bridgeErrorCount)")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Latest By Scope") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("World", value: summary.activityBreakdown.latestWorldAction?.title ?? "None")
                        LabeledContent("Node", value: summary.activityBreakdown.latestNodeActivity?.title ?? "None")
                        LabeledContent("Edge", value: summary.activityBreakdown.latestEdgeActivity?.title ?? "None")
                        LabeledContent("Errors", value: summary.activityBreakdown.latestBridgeError?.title ?? "None")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.vertical, 2)
        }
    }
}
