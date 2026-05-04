import KernelBridge
import ShellSurfaces
import SwiftUI

public struct ShellActivityWindowView: View {
    @State private var controller: SwiftShellWorkspaceController
    @SceneStorage("ShellActivityWindow.scope") private var storedScope = KernelEventScope.all.rawValue

    public init(environment: SwiftShellEnvironment) {
        _controller = State(initialValue: SwiftShellWorkspaceController(environment: environment))
    }

    public var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Shell Activity")
                    .font(.headline)
                Text("A dedicated activity window over the shared bridge event projection.")
                    .foregroundStyle(.secondary)

                Picker("Activity Scope", selection: scopeBinding) {
                    ForEach(KernelEventScope.allCases) { scope in
                        Text(scope.title)
                            .tag(scope)
                    }
                }
                .pickerStyle(.segmented)

                GroupBox("Activity Summary") {
                    VStack(alignment: .leading, spacing: 8) {
                        LabeledContent("Visible events", value: "\(filteredEvents.count)")
                        LabeledContent("Latest", value: activitySummary.latestEvent?.title ?? "No matching events")
                        if let latest = activitySummary.latestEvent, let detail = latest.detail {
                            LabeledContent("Context", value: detail)
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                }

                if filteredEvents.isEmpty {
                    ContentUnavailableView(
                        "No Matching Activity",
                        systemImage: "bolt.horizontal.circle",
                        description: Text("Adjust the scope or wait for the bridge to emit more runtime activity.")
                    )
                    .frame(maxWidth: .infinity)
                } else {
                    GroupBox("Recent Activity") {
                        VStack(alignment: .leading, spacing: 8) {
                            ForEach(Array(filteredEvents.enumerated()), id: \.offset) { _, event in
                                KernelEventPresentationRow(presentation: event)
                            }
                        }
                        .frame(maxWidth: .infinity, alignment: .leading)
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding()
        }
        .navigationTitle("Shell Activity")
        .task {
            await controller.bootstrapIfNeeded()
        }
    }

    private var scopeBinding: Binding<KernelEventScope> {
        Binding(
            get: {
                KernelEventScope(rawValue: storedScope) ?? .all
            },
            set: { newValue in
                storedScope = newValue.rawValue
            }
        )
    }

    private var filteredEvents: [KernelEventPresentation] {
        KernelEventPresentation.filteredEvents(
            from: controller.events,
            scope: KernelEventScope(rawValue: storedScope) ?? .all,
            limit: 8
        )
    }

    private var activitySummary: KernelActivitySummary {
        KernelActivitySummary(
            events: controller.events,
            scope: KernelEventScope(rawValue: storedScope) ?? .all
        )
    }
}
