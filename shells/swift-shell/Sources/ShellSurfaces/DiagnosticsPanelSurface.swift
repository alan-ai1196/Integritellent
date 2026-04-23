import SwiftUI

public struct DiagnosticsPanelSurface: View {
    public var summary: ShellDiagnosticsSummary
    public var activeBottomPanel: ShellBottomPanel?

    public init(summary: ShellDiagnosticsSummary, activeBottomPanel: ShellBottomPanel? = nil) {
        self.summary = summary
        self.activeBottomPanel = activeBottomPanel
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Diagnostics")
                    .font(.headline)
                Text("A shell-native utility summary over bridge roots, provider inventory, shared registry counts, and recent bridge-backed activity.")
                    .foregroundStyle(.secondary)

                ShellUtilityDestinationsGroup(
                    activeBottomPanel: activeBottomPanel,
                    message: "Jump between the bounded main utility panels or open detached auxiliary windows from this shared diagnostics surface."
                )

                GroupBox("Runtime Roots") {
                    if summary.runtimeRootRows.isEmpty {
                        ContentUnavailableView(
                            "No Runtime Roots",
                            systemImage: "internaldrive",
                            description: Text("Bridge runtime roots will appear here once the shell is composed with a process transport configuration.")
                        )
                        .frame(maxWidth: .infinity)
                    } else {
                        VStack(alignment: .leading, spacing: 8) {
                            ForEach(summary.runtimeRootRows) { row in
                                LabeledContent(row.title, value: row.value)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }

                GroupBox("Bridge Transport") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Mode", value: summary.bridgeTransportModeTitle)
                        LabeledContent("Boundary", value: summary.bridgeBoundaryTransportKind)
                        LabeledContent("Contract", value: summary.bridgeContractVersion)
                        LabeledContent("Preview status") {
                            Text(summary.previewFallbackStatus)
                                .multilineTextAlignment(.trailing)
                        }
                        if let bridgeHostPath = summary.bridgeHostPath {
                            LabeledContent("Host path") {
                                Text(bridgeHostPath)
                                    .multilineTextAlignment(.trailing)
                                    .textSelection(.enabled)
                            }
                        } else {
                            LabeledContent("Host path", value: "No bridge host resolved")
                        }
                        LabeledContent("Notes") {
                            Text(summary.bridgeTransportSummary)
                                .multilineTextAlignment(.trailing)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Bridge Operation Coverage") {
                    if summary.supportedBridgeOperations.isEmpty {
                        ContentUnavailableView(
                            "No Bridge Coverage Details",
                            systemImage: "questionmark.diamond",
                            description: Text("Open the dedicated Diagnostics window to inspect composed bridge operation coverage and preview fallback boundaries.")
                        )
                        .frame(maxWidth: .infinity)
                    } else {
                        VStack(alignment: .leading, spacing: 10) {
                            VStack(alignment: .leading, spacing: 8) {
                                LabeledContent("Bridge-backed", value: "\(summary.bridgeBackedOperationCount)")
                                LabeledContent("Preview fallback", value: "\(summary.previewFallbackOperationCount)")
                                LabeledContent("Preview-only", value: "\(summary.previewOnlyOperationCount)")
                                LabeledContent("Coverage basis") {
                                    Text(summary.bridgeCoverageSummary)
                                        .multilineTextAlignment(.trailing)
                                }
                                LabeledContent("Boundary notes") {
                                    Text(summary.bridgeBoundaryNotes)
                                        .multilineTextAlignment(.trailing)
                                }
                            }

                            ForEach(summary.supportedBridgeOperations) { operation in
                                VStack(alignment: .leading, spacing: 4) {
                                    LabeledContent(operation.title) {
                                        Label(operation.support.title, systemImage: operation.support.systemImage)
                                            .labelStyle(.titleAndIcon)
                                    }
                                    Text(operation.detail)
                                        .font(.caption)
                                        .foregroundStyle(.secondary)
                                }
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }

                GroupBox("Provider Runtime") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Count", value: "\(summary.providerNames.count)")
                        LabeledContent("Providers") {
                            Text(summary.providerSummary)
                                .multilineTextAlignment(.trailing)
                                .textSelection(.enabled)
                        }
                        LabeledContent("Fetch transport") {
                            Text(summary.fetchRuntimeSummary)
                                .multilineTextAlignment(.trailing)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Shared Projections") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Capabilities", value: "\(summary.capabilityCount)")
                        LabeledContent("Built-in templates", value: "\(summary.builtInTemplateCount)")
                        LabeledContent("User templates", value: "\(summary.userTemplateCount)")
                        LabeledContent("All templates", value: "\(summary.totalTemplateCount)")
                        if let overview = summary.overview {
                            LabeledContent("Workspace", value: overview.workspaceTitle)
                            LabeledContent("Nodes", value: "\(overview.nodeCount)")
                            LabeledContent("Edges", value: "\(overview.edgeCount)")
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                GroupBox("Bridge Activity") {
                    if let latestEvent = summary.activitySummary.latestEvent {
                        VStack(alignment: .leading, spacing: 8) {
                            LabeledContent("Acknowledged events", value: "\(summary.activitySummary.acknowledgedEventCount)")
                            LabeledContent("World actions", value: "\(summary.activityBreakdown.worldActionCount)")
                            LabeledContent("Node activity", value: "\(summary.activityBreakdown.nodeActivityCount)")
                            LabeledContent("Edge activity", value: "\(summary.activityBreakdown.edgeActivityCount)")
                            LabeledContent("Bridge errors", value: "\(summary.activityBreakdown.bridgeErrorCount)")
                            LabeledContent("Latest event", value: latestEvent.title)
                            if let correlationID = latestEvent.correlationID {
                                LabeledContent("Correlation", value: correlationID)
                            }
                            if let detail = latestEvent.detail {
                                LabeledContent("Context") {
                                    Text(detail)
                                        .multilineTextAlignment(.trailing)
                                }
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    } else {
                        ContentUnavailableView(
                            "No Bridge Activity",
                            systemImage: "bolt.horizontal.circle",
                            description: Text("Acknowledged world actions and bridge errors will appear here when the shell receives bridge-backed event projections.")
                        )
                        .frame(maxWidth: .infinity)
                    }
                }

                GroupBox("Recent Diagnostics Activity") {
                    if summary.recentAcknowledgedEvents.isEmpty {
                        ContentUnavailableView(
                            "No Recent Diagnostics Activity",
                            systemImage: "waveform.path.ecg",
                            description: Text("Diagnostics stays read-only and reflects shared activity as the bridge emits events.")
                        )
                        .frame(maxWidth: .infinity)
                    } else {
                        VStack(alignment: .leading, spacing: 8) {
                            ForEach(Array(summary.recentAcknowledgedEvents.enumerated()), id: \.offset) { _, event in
                                KernelEventPresentationRow(presentation: event)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }

                GroupBox("Recent Bridge Errors") {
                    if summary.recentBridgeErrors.isEmpty {
                        ContentUnavailableView(
                            "No Bridge Errors",
                            systemImage: "checkmark.shield",
                            description: Text("Bridge transport and shared projections are currently reporting without surfaced errors.")
                        )
                        .frame(maxWidth: .infinity)
                    } else {
                        VStack(alignment: .leading, spacing: 8) {
                            ForEach(Array(summary.recentBridgeErrors.enumerated()), id: \.offset) { _, event in
                                KernelEventPresentationRow(presentation: event)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.vertical, 2)
        }
    }
}
