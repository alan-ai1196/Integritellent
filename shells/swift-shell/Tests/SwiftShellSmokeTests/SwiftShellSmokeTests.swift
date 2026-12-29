import FetchRuntime
import Foundation
import GraphCanvas
import KernelBridge
import LLMRuntime
import ShellSurfaces
import SwiftShellApp
import Testing

@Test
func kernelBridgeCodecRoundTripsWorkspace() throws {
    let codec = KernelBridgeCodec()
    let data = try codec.encodeWorkspace(.bootstrap)
    let decoded = try codec.decodeWorkspace(from: data)

    #expect(decoded.workspaceID == WorkspaceGraphSnapshot.bootstrap.workspaceID)
    #expect(decoded.nodes.count == WorkspaceGraphSnapshot.bootstrap.nodes.count)
}

@Test
func fetchRequestBuilderAddsAuthorizationHeader() {
    let request = FetchRequest(url: URL(string: "https://example.com")!)
    let authorized = FetchRequestBuilder.authorized(request: request, bearerToken: "token-123")

    #expect(authorized.headers["Authorization"] == "Bearer token-123")
}

@Test
func capabilityDescriptorsProjectIntoToolDefinitions() {
    let definitions = ToolCallBridge.toolDefinitions(
        from: [
            CapabilityDescriptor(
                id: "cap.fetch",
                name: "builtin.fetch",
                kind: "network.fetch",
                summary: "Fetches remote content."
            )
        ]
    )

    #expect(definitions.count == 1)
    #expect(definitions.first?.name == "builtin.fetch")
}

@Test
@MainActor
func shellCommandRoutesIncludeAuxiliaryWindows() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())

    if case .openAuxiliaryWindow(let route) = controller.route(for: ShellCommandItem(id: "window.open.overview", title: "", subtitle: "")) {
        #expect(route == .overview)
    } else {
        Issue.record("Expected overview window route")
    }

    if case .openAuxiliaryWindow(let route) = controller.route(for: ShellCommandItem(id: "window.open.activity", title: "", subtitle: "")) {
        #expect(route == .activity)
    } else {
        Issue.record("Expected activity window route")
    }

    if case .openAuxiliaryWindow(let route) = controller.route(for: ShellCommandItem(id: "window.open.diagnostics", title: "", subtitle: "")) {
        #expect(route == .diagnostics)
    } else {
        Issue.record("Expected diagnostics window route")
    }
}

@Test
@MainActor
func shellCommandRoutesIncludeBottomPanels() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())

    if case .showBottomPanel(let route) = controller.route(for: ShellCommandItem(id: "panel.show.overview", title: "", subtitle: "")) {
        #expect(route == .overview)
    } else {
        Issue.record("Expected overview panel route")
    }

    if case .showBottomPanel(let route) = controller.route(for: ShellCommandItem(id: "panel.show.run", title: "", subtitle: "")) {
        #expect(route == .run)
    } else {
        Issue.record("Expected run panel route")
    }

    if case .showBottomPanel(let route) = controller.route(for: ShellCommandItem(id: "panel.show.audit", title: "", subtitle: "")) {
        #expect(route == .audit)
    } else {
        Issue.record("Expected audit panel route")
    }

    if case .showBottomPanel(let route) = controller.route(for: ShellCommandItem(id: "panel.show.templates", title: "", subtitle: "")) {
        #expect(route == .templates)
    } else {
        Issue.record("Expected templates panel route")
    }

    if case .showBottomPanel(let route) = controller.route(for: ShellCommandItem(id: "panel.show.diagnostics", title: "", subtitle: "")) {
        #expect(route == .diagnostics)
    } else {
        Issue.record("Expected diagnostics panel route")
    }
}

@Test
@MainActor
func shellCommandRoutesIncludeSelectedNodeMutations() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())

    if case .duplicateSelectedNode = controller.route(for: ShellCommandItem(id: "node.duplicate.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-node duplicate route")
    }

    if case .updateSelectedNode = controller.route(for: ShellCommandItem(id: "node.update.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-node update route")
    }

    if case .deleteSelectedNode = controller.route(for: ShellCommandItem(id: "node.delete.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-node delete route")
    }
}

@Test
@MainActor
func shellCommandRoutesIncludeSelectedEdgeMutations() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())

    if case .duplicateSelectedEdge = controller.route(for: ShellCommandItem(id: "edge.duplicate.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-edge duplicate route")
    }

    if case .updateSelectedEdge = controller.route(for: ShellCommandItem(id: "edge.update.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-edge update route")
    }

    if case .deleteSelectedEdge = controller.route(for: ShellCommandItem(id: "edge.delete.selected", title: "", subtitle: "")) {
    } else {
        Issue.record("Expected selected-edge delete route")
    }
}

@Test
func graphSelectionModelKeepsNodeAndEdgeSelectionMutuallyExclusive() {
    let selection = GraphSelectionModel()

    selection.applySelectionTarget(.edge("edge.demo"))
    #expect(selection.selectedEdgeID == "edge.demo")
    #expect(selection.selectedNodeID == nil)

    selection.applySelectionTarget(.node("node.demo"))
    #expect(selection.selectedNodeID == "node.demo")
    #expect(selection.selectedEdgeID == nil)

    selection.applyHoverTarget(.edge("edge.hover"))
    #expect(selection.hoveredEdgeID == "edge.hover")
    #expect(selection.hoveredNodeID == nil)

    selection.applyHoverTarget(.node("node.hover"))
    #expect(selection.hoveredNodeID == "node.hover")
    #expect(selection.hoveredEdgeID == nil)
}

@Test
@MainActor
func postReloadSelectionFallbackSelectsNewlyCreatedNode() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let selection = GraphSelectionModel()

    controller.applyPostReloadSelectionFallback(
        actionType: "node.create",
        nodeIDsBeforeDispatch: [],
        edgeIDsBeforeDispatch: [],
        selection: selection
    )

    #expect(selection.selectedNodeID == WorkspaceGraphSnapshot.bootstrap.nodes.first?.id)
}

@Test
func shellCommandCatalogIncludesBottomPanelsAndSeparateAuxiliaryWindows() {
    let commandIDs = Set(ShellCommandCatalog.items(capabilities: []).map(\.id))
    let bottomPanelCommandIDs = Set(ShellBottomPanel.allCases.map(\.commandID))
    let auxiliaryWindowCommandIDs: Set<String> = [
        "window.open.overview",
        "window.open.activity",
        "window.open.diagnostics",
    ]

    #expect(bottomPanelCommandIDs.isSubset(of: commandIDs))
    #expect(auxiliaryWindowCommandIDs.isSubset(of: commandIDs))
    #expect(bottomPanelCommandIDs.isDisjoint(with: auxiliaryWindowCommandIDs))
    #expect(bottomPanelCommandIDs.count == ShellBottomPanel.allCases.count)
}

@Test
func shellCommandCatalogIncludesBridgeBackedDuplicateNode() {
    let commandIDs = Set(ShellCommandCatalog.items(capabilities: []).map(\.id))

    #expect(commandIDs.contains("node.duplicate.selected"))
}

@Test
func shellCommandCatalogIncludesBridgeBackedDuplicateEdge() {
    let commandIDs = Set(ShellCommandCatalog.items(capabilities: []).map(\.id))

    #expect(commandIDs.contains("edge.duplicate.selected"))
}

@Test
func previewBridgeExposesTemplateRegistry() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let catalog = try await bridge.queryTemplateRegistry()

    #expect(!catalog.builtIn.isEmpty)
    #expect(catalog.builtIn.first?.templateKind == "template_release_projection")
}

@Test
func previewBridgeExportsTemplateProjection() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let result = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: "workspace.preview",
            name: "Preview Template",
            description: "Preview export"
        )
    )

    #expect(result.templateKind == "template_release_projection")
    #expect(result.templatePromotionState == "candidate")
    #expect(!result.narrativeRefs.isEmpty)
}

@Test
func previewBridgeImportsTemplateProjection() async throws {
    let bridge = ShellKernelBridgeClient(transport: PreviewKernelTransport())
    let result = try await bridge.importTemplate(
        TemplateImportRequest(zipPath: "preview://templates/getting-started.integritellent-template.zip")
    )

    #expect(result.workspaceID == "workspace.preview.imported")
    #expect(!result.narrativeRefs.isEmpty)
}

@Test
func templateRegistryCatalogFiltersStructuredFields() {
    let results = TemplateRegistryCatalog.preview.filteredEntries(
        query: "getting",
        source: .builtIn
    )

    #expect(results.count == 1)
    #expect(results.first?.id == "getting-started")
}

@Test
func templateRegistryQueryMergesWithConfiguredDefaults() {
    let defaults = TemplateRegistryQuery(
        templatesDirectory: "/tmp/templates",
        appDataDirectory: "/tmp/appdata"
    )

    let merged = TemplateRegistryQuery(appDataDirectory: "/tmp/isolated-appdata").merged(over: defaults)

    #expect(merged?.templatesDirectory == "/tmp/templates")
    #expect(merged?.appDataDirectory == "/tmp/isolated-appdata")
}

@Test
func processTransportConfigurationReadsRuntimeOverridesFromEnvironment() {
    let configuration = ProcessTransportConfiguration.fromEnvironment(
        [
            "INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB": " /tmp/swift-shell.db ",
            "INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR": "/tmp/templates",
            "INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR": "/tmp/appdata",
        ]
    )

    #expect(configuration.workspaceDatabasePath == "/tmp/swift-shell.db")
    #expect(configuration.templatesDirectory == "/tmp/templates")
    #expect(configuration.appDataDirectory == "/tmp/appdata")
    #expect(configuration.effectiveWorkspaceDatabasePath == "/tmp/swift-shell.db")
    #expect(
        configuration.templateRegistryQuery ==
        TemplateRegistryQuery(
            templatesDirectory: "/tmp/templates",
            appDataDirectory: "/tmp/appdata"
        )
    )
}

@Test
func processTransportConfigurationDerivesWorkspaceDatabasePathFromAppDataDirectory() {
    let configuration = ProcessTransportConfiguration(appDataDirectory: "/tmp/isolated-appdata")

    #expect(configuration.workspaceDatabasePath == nil)
    #expect(configuration.effectiveWorkspaceDatabasePath == "/tmp/isolated-appdata/workspace/integritellent.db")
}

@Test
func kernelEventPresentationUsesNestedWorldActionEnvelope() {
    let event = KernelEnvelope(
        kind: .event,
        messageName: "event.stream.item",
        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
        actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
        payload: [
            "kind": .string("world.action"),
            "ts": .string("2026-04-13T00:00:00Z"),
            "payload": .object(
                [
                    "name": .string("edge.updated"),
                    "correlation_id": .string("corr-123"),
                    "context": .object(["workspace_id": .string("workspace.demo")]),
                    "target": .object(
                        [
                            "entity_type": .string("edge"),
                            "entity_id": .string("edge.demo"),
                        ]
                    ),
                ]
            ),
        ]
    )

    let presentation = KernelEventPresentation(event: event)

    #expect(presentation.title == "edge.updated")
    #expect(presentation.channel == "world.action")
    #expect(presentation.correlationID == "corr-123")
    #expect(presentation.entityType == "edge")
    #expect(presentation.entityID == "edge.demo")
    #expect(presentation.subtitle.contains("world.action"))
    #expect(presentation.subtitle.contains("edge edge.demo"))
    #expect(presentation.subtitle.contains("corr corr-123"))
    #expect(presentation.detail == "workspace workspace.demo")
    #expect(presentation.statusSummary == "edge.updated • edge edge.demo • corr corr-123 • workspace workspace.demo")
    #expect(presentation.shouldAcknowledgeInStatusLine)
}

@Test
func kernelEventPresentationFallsBackToEnvelopeFields() {
    let event = KernelEnvelope(
        kind: .event,
        messageName: "bridge.host.error",
        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
        actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
        context: [
            "workspace_id": .string("workspace.fallback"),
        ],
        payload: [
            "message": .string("example"),
            "ts": .string("2026-04-13T00:00:00Z"),
        ],
        correlationID: "corr-fallback"
    )

    let presentation = KernelEventPresentation(event: event)

    #expect(presentation.title == "bridge.host.error")
    #expect(presentation.channel == nil)
    #expect(presentation.correlationID == "corr-fallback")
    #expect(presentation.entityType == nil)
    #expect(presentation.entityID == nil)
    #expect(presentation.subtitle.contains("event"))
    #expect(presentation.subtitle.contains("corr corr-fallback"))
    #expect(presentation.detail == "workspace workspace.fallback")
    #expect(presentation.statusSummary == "bridge.host.error • corr corr-fallback • workspace workspace.fallback")
    #expect(presentation.shouldAcknowledgeInStatusLine)
}

@Test
func kernelEventPresentationDoesNotAcknowledgeNonWorldStreamItems() {
    let event = KernelEnvelope(
        kind: .event,
        messageName: "event.stream.bootstrap",
        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
        actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
        payload: [
            "message": .string("bootstrap"),
        ]
    )

    let presentation = KernelEventPresentation(event: event)

    #expect(!presentation.shouldAcknowledgeInStatusLine)
}

@Test
func kernelEventPresentationRecentAcknowledgedEventsFiltersAndLimits() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.bootstrap",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [:]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.created"),
                        "correlation_id": .string("corr-node"),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "bridge.host.error",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
            payload: [
                "message": .string("example"),
            ]
        ),
    ]

    let presentations = KernelEventPresentation.recentAcknowledgedEvents(from: events, limit: 2)

    #expect(presentations.count == 2)
    #expect(presentations[0].title == "node.created")
    #expect(presentations[1].title == "bridge.host.error")
}

@Test
func kernelActivitySummaryTracksLatestAcknowledgedEvent() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("edge.updated"),
                        "correlation_id": .string("corr-edge"),
                        "context": .object(["workspace_id": .string("workspace.summary")]),
                        "target": .object(
                            [
                                "entity_type": .string("edge"),
                                "entity_id": .string("edge.summary"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.bootstrap",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [:]
        ),
    ]

    let summary = KernelActivitySummary(events: events)

    #expect(summary.acknowledgedEventCount == 1)
    #expect(summary.latestEvent?.title == "edge.updated")
    #expect(summary.latestEvent?.correlationID == "corr-edge")
    #expect(summary.latestEvent?.detail == "workspace workspace.summary")
}

@Test
func kernelActivitySummaryCanScopeToEdgeActivity() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.summary"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("edge.deleted"),
                        "correlation_id": .string("corr-edge"),
                        "target": .object(
                            [
                                "entity_type": .string("edge"),
                                "entity_id": .string("edge.summary"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
    ]

    let summary = KernelActivitySummary(events: events, scope: .edgeActivity)

    #expect(summary.acknowledgedEventCount == 1)
    #expect(summary.latestEvent?.title == "edge.deleted")
    #expect(summary.latestEvent?.entityType == "edge")
    #expect(summary.latestEvent?.entityID == "edge.summary")
}

@Test
func kernelActivitySummaryCanScopeToBridgeErrors() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.summary"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "bridge.host.error",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
            payload: [:]
        ),
    ]

    let summary = KernelActivitySummary(events: events, scope: .bridgeErrors)

    #expect(summary.acknowledgedEventCount == 1)
    #expect(summary.latestEvent?.title == "bridge.host.error")
}

@Test
func shellOverviewSummaryAggregatesSharedProjectionCounts() {
    let summary = ShellOverviewSummary(
        workspace: WorkspaceGraphSnapshot(
            workspaceID: "workspace.summary",
            workspaceTitle: "Summary Workspace",
            nodes: [
                NodeDescriptor(id: "node.1", title: "Node 1", kind: "note", position: GraphPoint(x: 1, y: 1)),
                NodeDescriptor(id: "node.2", title: "Node 2", kind: "note", position: GraphPoint(x: 2, y: 2)),
            ],
            edges: [
                EdgeDescriptor(id: "edge.1", fromNodeID: "node.1", toNodeID: "node.2", kind: "reference", label: "Edge 1"),
            ]
        ),
        capabilityCount: 3,
        templates: TemplateRegistryCatalog(
            builtIn: TemplateRegistryCatalog.preview.builtIn,
            user: [
                TemplateRegistryEntry(
                    id: "user.template",
                    name: "User Template",
                    description: nil,
                    tabCount: 1,
                    paneCount: 1,
                    templateKind: "template_release_projection",
                    templatePromotionState: "candidate",
                    sourceAssetRef: nil,
                    sourceRevisionRef: nil,
                    sourceWorkspaceRef: "workspace.user",
                    narrativeRefs: [],
                    included: TemplateRegistryIncludes(urls: false, scroll: false, screenshot: false, mhtml: false),
                    zipPath: "/tmp/user-template.zip",
                    folderPath: "/tmp",
                    readmePath: nil,
                    shareCardPath: nil,
                    source: "user"
                ),
            ]
        ),
        events: [
            KernelEnvelope(
                kind: .event,
                messageName: "event.stream.item",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
                payload: [
                    "kind": .string("world.action"),
                    "payload": .object(
                        [
                            "name": .string("node.created"),
                        ]
                    ),
                ]
            ),
        ]
    )

    #expect(summary.workspaceTitle == "Summary Workspace")
    #expect(summary.nodeCount == 2)
    #expect(summary.edgeCount == 1)
    #expect(summary.capabilityCount == 3)
    #expect(summary.builtInTemplateCount == TemplateRegistryCatalog.preview.builtIn.count)
    #expect(summary.userTemplateCount == 1)
    #expect(summary.activitySummary.acknowledgedEventCount == 1)
    #expect(summary.activitySummary.latestEvent?.title == "node.created")
}

@Test
func shellOverviewSummaryBuildsActivityBreakdown() {
    let summary = ShellOverviewSummary(
        workspace: WorkspaceGraphSnapshot(
            workspaceID: "workspace.summary.breakdown",
            workspaceTitle: "Breakdown Workspace",
            nodes: [],
            edges: []
        ),
        capabilityCount: 0,
        templates: TemplateRegistryCatalog(builtIn: [], user: []),
        events: [
            KernelEnvelope(
                kind: .event,
                messageName: "event.stream.item",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
                payload: [
                    "kind": .string("world.action"),
                    "payload": .object(
                        [
                            "name": .string("node.updated"),
                            "target": .object(
                                [
                                    "entity_type": .string("node"),
                                    "entity_id": .string("node.breakdown"),
                                ]
                            ),
                        ]
                    ),
                ]
            ),
            KernelEnvelope(
                kind: .event,
                messageName: "event.stream.item",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
                payload: [
                    "kind": .string("world.action"),
                    "payload": .object(
                        [
                            "name": .string("edge.deleted"),
                            "target": .object(
                                [
                                    "entity_type": .string("edge"),
                                    "entity_id": .string("edge.breakdown"),
                                ]
                            ),
                        ]
                    ),
                ]
            ),
            KernelEnvelope(
                kind: .event,
                messageName: "bridge.host.error",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
                payload: [:]
            ),
        ]
    )

    #expect(summary.activityBreakdown.worldActionCount == 2)
    #expect(summary.activityBreakdown.nodeActivityCount == 1)
    #expect(summary.activityBreakdown.edgeActivityCount == 1)
    #expect(summary.activityBreakdown.bridgeErrorCount == 1)
    #expect(summary.activityBreakdown.latestWorldAction?.title == "node.updated")
    #expect(summary.activityBreakdown.latestNodeActivity?.entityID == "node.breakdown")
    #expect(summary.activityBreakdown.latestEdgeActivity?.entityID == "edge.breakdown")
    #expect(summary.activityBreakdown.latestBridgeError?.title == "bridge.host.error")
}

@Test
func shellDiagnosticsSummaryAggregatesRuntimeRegistryAndBridgeState() {
    let summary = ShellDiagnosticsSummary(
        fetchRuntimeSummary: "URLSession-backed request/response + streaming transport scaffold.",
        providerNames: ["openai-compatible", "local-llm"],
        bridgeRuntimeConfiguration: ProcessTransportConfiguration(
            templatesDirectory: "/tmp/diagnostics/templates",
            appDataDirectory: "/tmp/diagnostics/appdata"
        ),
        capabilityCount: 4,
        templates: TemplateRegistryCatalog(
            builtIn: TemplateRegistryCatalog.preview.builtIn,
            user: [
                TemplateRegistryEntry(
                    id: "user.template",
                    name: "User Template",
                    description: nil,
                    tabCount: 1,
                    paneCount: 1,
                    templateKind: "template_release_projection",
                    templatePromotionState: "candidate",
                    sourceAssetRef: nil,
                    sourceRevisionRef: nil,
                    sourceWorkspaceRef: "workspace.user",
                    narrativeRefs: [],
                    included: TemplateRegistryIncludes(urls: false, scroll: false, screenshot: false, mhtml: false),
                    zipPath: "/tmp/user-template.zip",
                    folderPath: "/tmp",
                    readmePath: nil,
                    shareCardPath: nil,
                    source: "user"
                ),
            ]
        ),
        events: [
            KernelEnvelope(
                kind: .event,
                messageName: "event.stream.item",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
                payload: [
                    "kind": .string("world.action"),
                    "payload": .object(
                        [
                            "name": .string("node.created"),
                            "correlation_id": .string("corr-diag-node"),
                            "target": .object(
                                [
                                    "entity_type": .string("node"),
                                    "entity_id": .string("node.diag"),
                                ]
                            ),
                        ]
                    ),
                ]
            ),
            KernelEnvelope(
                kind: .event,
                messageName: "bridge.host.error",
                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
                payload: [
                    "message": .string("example"),
                ]
            ),
        ]
    )

    #expect(summary.fetchRuntimeSummary.contains("URLSession-backed"))
    #expect(summary.providerSummary == "openai-compatible, local-llm")
    #expect(summary.runtimeRootRows.count == 2)
    #expect(summary.runtimeRootRows[0].title == "Workspace DB")
    #expect(summary.runtimeRootRows[0].value == "/tmp/diagnostics/appdata/workspace/integritellent.db")
    #expect(summary.runtimeRootRows[1].title == "Template registry roots")
    #expect(summary.runtimeRootRows[1].value.contains("/tmp/diagnostics/templates"))
    #expect(summary.runtimeRootRows[1].value.contains("/tmp/diagnostics/appdata"))
    #expect(summary.capabilityCount == 4)
    #expect(summary.builtInTemplateCount == TemplateRegistryCatalog.preview.builtIn.count)
    #expect(summary.userTemplateCount == 1)
    #expect(summary.totalTemplateCount == TemplateRegistryCatalog.preview.builtIn.count + 1)
    #expect(summary.activitySummary.acknowledgedEventCount == 2)
    #expect(summary.activityBreakdown.worldActionCount == 1)
    #expect(summary.activityBreakdown.bridgeErrorCount == 1)
    #expect(summary.recentAcknowledgedEvents.count == 2)
    #expect(summary.recentAcknowledgedEvents.first?.title == "node.created")
    #expect(summary.recentBridgeErrors.count == 1)
    #expect(summary.recentBridgeErrors.first?.title == "bridge.host.error")
}

@Test
func shellDiagnosticsSummaryFallsBackToDefaultRuntimeLabels() {
    let summary = ShellDiagnosticsSummary(
        fetchRuntimeSummary: "fetch",
        providerNames: [],
        bridgeRuntimeConfiguration: ProcessTransportConfiguration(),
        capabilityCount: 0,
        templates: TemplateRegistryCatalog(builtIn: [], user: []),
        events: []
    )

    #expect(summary.providerSummary == "No configured providers")
    #expect(summary.runtimeRootRows.count == 2)
    #expect(summary.runtimeRootRows[0].value == "default runtime path")
    #expect(summary.runtimeRootRows[1].value.contains("default discovery"))
    #expect(summary.runtimeRootRows[1].value.contains("default appdata"))
    #expect(summary.capabilityCount == 0)
    #expect(summary.totalTemplateCount == 0)
    #expect(summary.recentAcknowledgedEvents.isEmpty)
    #expect(summary.recentBridgeErrors.isEmpty)
}

@Test
func kernelEventPresentationRecentAcknowledgedEventsCanFilterByEntity() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "correlation_id": .string("corr-node-a"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.a"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "correlation_id": .string("corr-node-b"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.b"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
    ]

    let filtered = KernelEventPresentation.recentAcknowledgedEvents(
        from: events,
        matchingEntityType: "node",
        entityID: "node.b",
        limit: 3
    )

    #expect(filtered.count == 1)
    #expect(filtered.first?.entityID == "node.b")
    #expect(filtered.first?.correlationID == "corr-node-b")
}

@Test
func kernelEventPresentationRecentAcknowledgedEventsCanFilterForSelectedEdgeInspectorSlice() {
    let events = [
        makeEdgeInspectorEvent(
            name: "edge.updated",
            correlationID: "corr-edge-a",
            entityID: "edge.a"
        ),
        makeEdgeInspectorEvent(
            name: "edge.deleted",
            correlationID: "corr-edge-b-1",
            entityID: "edge.b"
        ),
        makeEdgeInspectorEvent(
            name: "edge.updated",
            correlationID: "corr-edge-b-2",
            entityID: "edge.b"
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "correlation_id": .string("corr-node-z"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.z"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
    ]

    let filtered = KernelEventPresentation.recentAcknowledgedEvents(
        from: events,
        matchingEntityType: "edge",
        entityID: "edge.b",
        limit: 3
    )

    #expect(filtered.count == 2)
    #expect(filtered.allSatisfy { $0.entityType == "edge" && $0.entityID == "edge.b" })
    #expect(filtered.map(\.title) == ["edge.deleted", "edge.updated"])
    #expect(filtered.map(\.correlationID) == ["corr-edge-b-1", "corr-edge-b-2"])
}

@Test
@MainActor
func shellLocalSelectedEdgeStatePersistsAndReconcilesForInspectorPath() {
    let controller = SwiftShellWorkspaceController(environment: .bootstrapPreview())
    let edge = WorkspaceGraphSnapshot.bootstrap.edges.first ?? EdgeDescriptor(
        id: "edge.bootstrap",
        fromNodeID: "node.a",
        toNodeID: "node.b",
        kind: "reference",
        label: "Bootstrap Edge"
    )
    let workspaceWithEdge = WorkspaceGraphSnapshot(
        workspaceID: "workspace.inspect.edge",
        workspaceTitle: "Inspector Edge Workspace",
        nodes: WorkspaceGraphSnapshot.bootstrap.nodes,
        edges: [edge]
    )
    let workspaceWithoutEdge = WorkspaceGraphSnapshot(
        workspaceID: "workspace.inspect.empty",
        workspaceTitle: "Inspector Empty Workspace",
        nodes: WorkspaceGraphSnapshot.bootstrap.nodes,
        edges: []
    )

    controller.selectEdge(edge.id)
    #expect(controller.selectedEdgeID == edge.id)

    controller.reconcileSelectedEdge(in: workspaceWithEdge)
    #expect(controller.selectedEdgeID == edge.id)

    controller.reconcileSelectedEdge(in: workspaceWithoutEdge)
    #expect(controller.selectedEdgeID == nil)
}

@Test
@MainActor
func inspectorSurfaceCarriesSelectedEdgeSliceWithoutNodeSelection() {
    let edge = EdgeDescriptor(
        id: "edge.inspect",
        fromNodeID: "node.source",
        toNodeID: "node.target",
        kind: "reference",
        label: "Inspect Edge"
    )
    let edgeEvents = [
        KernelEventPresentation(
            event: makeEdgeInspectorEvent(
                name: "edge.updated",
                correlationID: "corr-inspect-edge",
                entityID: edge.id
            )
        ),
    ]
    let surface = InspectorSurface(
        selectedNode: nil,
        selectedEdge: edge,
        capabilityCount: 2,
        recentNodeEvents: [],
        recentEdgeEvents: edgeEvents
    )

    #expect(surface.selectedNode == nil)
    #expect(surface.selectedEdge?.id == edge.id)
    #expect(surface.recentNodeEvents.isEmpty)
    #expect(surface.recentEdgeEvents.count == 1)
    #expect(surface.recentEdgeEvents.first?.entityID == edge.id)
}

@Test
func processBackedSubscribeDoesNotEmitPreviewBootstrapWhenHostIsPresent() async {
    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: URL(fileURLWithPath: "/usr/bin/false"),
            fallback: PreviewKernelTransport()
        )
    )
    let stream = await bridge.subscribe(
        to: KernelEventSubscription(streamName: "world.events", workspaceID: "workspace.host")
    )

    let firstEventTask = Task<KernelEnvelope?, Never> {
        var iterator = stream.makeAsyncIterator()
        return await iterator.next()
    }

    let firstEvent = await waitForStreamedEvent(firstEventTask, timeout: .seconds(2))

    #expect(firstEvent?.messageName == "bridge.host.error")
    #expect(firstEvent?.meta["transport"]?.stringValue == "subprocess-flat-transport")
}

@Test
func kernelEventPresentationFilteredEventsRespectScope() {
    let events = [
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("node.updated"),
                        "target": .object(
                            [
                                "entity_type": .string("node"),
                                "entity_id": .string("node.alpha"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "event.stream.item",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
            payload: [
                "kind": .string("world.action"),
                "payload": .object(
                    [
                        "name": .string("edge.deleted"),
                        "target": .object(
                            [
                                "entity_type": .string("edge"),
                                "entity_id": .string("edge.alpha"),
                            ]
                        ),
                    ]
                ),
            ]
        ),
        KernelEnvelope(
            kind: .event,
            messageName: "bridge.host.error",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
            actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
            payload: [:]
        ),
    ]

    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .all).count == 3)
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .worldActions).count == 2)
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .nodeActivity).count == 1)
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .nodeActivity).first?.entityID == "node.alpha")
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .edgeActivity).count == 1)
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .edgeActivity).first?.entityID == "edge.alpha")
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .bridgeErrors).count == 1)
    #expect(KernelEventPresentation.filteredEvents(from: events, scope: .bridgeErrors).first?.title == "bridge.host.error")
}

private func makeEdgeInspectorEvent(
    name: String,
    correlationID: String,
    entityID: String
) -> KernelEnvelope {
    KernelEnvelope(
        kind: .event,
        messageName: "event.stream.item",
        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
        actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
        payload: [
            "kind": .string("world.action"),
            "payload": .object(
                [
                    "name": .string(name),
                    "correlation_id": .string(correlationID),
                    "target": .object(
                        [
                            "entity_type": .string("edge"),
                            "entity_id": .string(entityID),
                        ]
                    ),
                ]
            ),
        ]
    )
}

@Test
func hostBackedBridgeUsesIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let configuration = ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: configuration
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let exportResult = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: workspace.workspaceID,
            name: "Host Smoke Template",
            description: "Host-backed template export smoke",
            targetUserTemplateLibrary: true
        )
    )
    let catalog = try await bridge.queryTemplateRegistry()

    #expect(fileManager.fileExists(atPath: exportResult.zipPath))
    #expect(exportResult.zipPath.contains(appDataDirectory.path))
    #expect(catalog.user.contains(where: { $0.name == "Host Smoke Template" }))
}

@Test
func hostBackedBridgeImportsTemplateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-import-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let configuration = ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: configuration
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let exportResult = try await bridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: workspace.workspaceID,
            name: "Host Import Smoke Template",
            description: "Host-backed template import smoke",
            targetUserTemplateLibrary: true
        )
    )
    let importResult = try await bridge.importTemplate(
        TemplateImportRequest(
            zipPath: exportResult.zipPath,
            appDataDirectory: appDataDirectory.path
        )
    )
    let importedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: importResult.workspaceID)

    #expect(importResult.workspaceRoot.contains(appDataDirectory.path))
    #expect(importedWorkspace.workspaceID == importResult.workspaceID)
    #expect(importResult.readmePath?.contains(appDataDirectory.path) == true)
    #expect(importResult.shareCardPath?.contains(appDataDirectory.path) == true)
}

@Test
func hostBackedBridgeRejectsTemplateOperationFailuresWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-template-failure-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    do {
        _ = try await bridge.exportTemplate(
            TemplateExportRequest(
                workspaceID: "workspace.missing",
                name: "Missing Workspace Export",
                description: "This export should be rejected."
            )
        )
        Issue.record("Expected missing-workspace template export to be rejected.")
    } catch let error as ProcessTransportError {
        guard case .hostRejected = error else {
            Issue.record("Expected hostRejected, got \(error)")
            return
        }
    } catch {
        Issue.record("Expected ProcessTransportError, got \(error)")
    }

    do {
        _ = try await bridge.importTemplate(
            TemplateImportRequest(zipPath: tempRoot.appendingPathComponent("missing.zip").path)
        )
        Issue.record("Expected missing-zip template import to be rejected.")
    } catch let error as ProcessTransportError {
        guard case .hostRejected = error else {
            Issue.record("Expected hostRejected, got \(error)")
            return
        }
    } catch {
        Issue.record("Expected ProcessTransportError, got \(error)")
    }
}

@Test
func hostBackedBridgeImportsTemplateIntoConfiguredWorkspaceDatabaseWhenAppDataIsMissing() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-import-db-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let sourceAppDataDirectory = tempRoot.appendingPathComponent("source-appdata", isDirectory: true)
    try fileManager.createDirectory(at: sourceAppDataDirectory, withIntermediateDirectories: true)

    let sourceBridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: sourceAppDataDirectory.path)
        )
    )

    let sourceWorkspace = try await sourceBridge.queryWorkspaceGraph(workspaceID: nil)
    let exportResult = try await sourceBridge.exportTemplate(
        TemplateExportRequest(
            workspaceID: sourceWorkspace.workspaceID,
            name: "Configured DB Import Template",
            description: "Host-backed template import with only a workspace DB override."
        )
    )

    let targetAppDataDirectory = tempRoot.appendingPathComponent("target-appdata", isDirectory: true)
    let targetDatabasePath = targetAppDataDirectory
        .appendingPathComponent("workspace", isDirectory: true)
        .appendingPathComponent("integritellent.db")
    let targetBridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(workspaceDatabasePath: targetDatabasePath.path)
        )
    )

    let importResult = try await targetBridge.importTemplate(
        TemplateImportRequest(zipPath: exportResult.zipPath)
    )
    let importedWorkspace = try await targetBridge.queryWorkspaceGraph(workspaceID: importResult.workspaceID)

    #expect(importedWorkspace.workspaceID == importResult.workspaceID)
    #expect(importResult.workspaceRoot.contains(targetAppDataDirectory.path))
}

@Test
func hostBackedBridgeDispatchesNodeCreateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-dispatch-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let initialNodeCount = workspace.nodes.count
    let nodeTitle = "Host Dispatch Node \(UUID().uuidString.prefix(8))"
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(nodeTitle),
                "note": .string("Host-backed graph action smoke."),
                "x": .number(240),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "node.created")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(updatedWorkspace.workspaceID == workspace.workspaceID)
    #expect(updatedWorkspace.nodes.count == initialNodeCount + 1)
    #expect(updatedWorkspace.nodes.contains(where: { $0.title == nodeTitle }))
}

@Test
func hostBackedBridgeDispatchesNodeUpdateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-node-update-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let nodeTitle = "Host Update Node \(UUID().uuidString.prefix(8))"
    let initialNote = "Host-backed node update seed."
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(nodeTitle),
                "note": .string(initialNote),
                "x": .number(240),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let node = seededWorkspace.nodes.first(where: { $0.title == nodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed node was not created"])
    }

    let updatedTitle = "\(nodeTitle) Updated"
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.update"),
                "node_id": .string(node.id),
                "title": .string(updatedTitle),
                "node_type": .string("note.detail"),
                "note": .string("Host-backed node update smoke."),
                "x": .number(node.position.x + 32),
                "y": .number(node.position.y + 20),
                "w": .number(node.size.x + 24),
                "h": .number(node.size.y + 12),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "node.updated")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(
        (dispatchResult.emittedEvents.first?
            .payload["result"]?.objectValue?["node"]?.objectValue?["updated_at_ms"]?.numberValue ?? 0) > 1_000_000_000_000
    )
    #expect(
        updatedWorkspace.nodes.contains {
            $0.id == node.id &&
            $0.title == updatedTitle &&
            $0.kind == "note.detail" &&
            $0.position.x == node.position.x + 32 &&
            $0.position.y == node.position.y + 20 &&
            $0.size.x == node.size.x + 24 &&
            $0.size.y == node.size.y + 12
        }
    )
}

@Test
func hostBackedBridgeDispatchesNodeMoveIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-node-move-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let nodeTitle = "Host Move Node \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(nodeTitle),
                "note": .string("Host-backed node move seed."),
                "x": .number(240),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let node = seededWorkspace.nodes.first(where: { $0.title == nodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed node was not created"])
    }

    let movedPosition = GraphPoint(x: node.position.x + 180, y: node.position.y + 96)
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.update"),
                "node_id": .string(node.id),
                "x": .number(movedPosition.x),
                "y": .number(movedPosition.y),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let movedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "node.updated")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(
        movedWorkspace.nodes.contains {
            $0.id == node.id &&
            $0.position.x == movedPosition.x &&
            $0.position.y == movedPosition.y
        }
    )
}

@Test
func hostBackedBridgeDispatchesNodeDeleteIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-node-delete-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let nodeTitle = "Host Delete Node \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(nodeTitle),
                "note": .string("Host-backed node delete seed."),
                "x": .number(240),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let node = seededWorkspace.nodes.first(where: { $0.title == nodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed node was not created"])
    }

    let initialNodeCount = seededWorkspace.nodes.count
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.delete"),
                "node_id": .string(node.id),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "node.deleted")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(updatedWorkspace.nodes.count == initialNodeCount - 1)
    #expect(!updatedWorkspace.nodes.contains(where: { $0.id == node.id }))
}

@Test
func hostBackedBridgeDispatchesEdgeCreateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-edge-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let initialEdgeCount = workspace.edges.count
    let firstNodeTitle = "Edge Seed Node A \(UUID().uuidString.prefix(6))"
    let secondNodeTitle = "Edge Seed Node B \(UUID().uuidString.prefix(6))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(firstNodeTitle),
                "note": .string("Seed node for edge smoke."),
                "x": .number(180),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(secondNodeTitle),
                "note": .string("Seed node for edge smoke."),
                "x": .number(460),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let firstNode = seededWorkspace.nodes.first(where: { $0.title == firstNodeTitle }),
          let secondNode = seededWorkspace.nodes.first(where: { $0.title == secondNodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed nodes were not created"])
    }
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(firstNode.id),
                "to_node_id": .string(secondNode.id),
                "relation_type": .string("reference"),
                "label": .string("Host Edge \(UUID().uuidString.prefix(8))"),
                "weakened": .bool(false),
                "broken": .bool(false),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "edge.created")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(updatedWorkspace.edges.count == initialEdgeCount + 1)
    #expect(updatedWorkspace.edges.contains(where: { $0.fromNodeID == firstNode.id && $0.toNodeID == secondNode.id }))
}

@Test
func hostBackedBridgeDispatchesEdgeUpdateIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-edge-update-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let initialEdgeCount = workspace.edges.count
    let firstNodeTitle = "Edge Update Seed A \(UUID().uuidString.prefix(6))"
    let secondNodeTitle = "Edge Update Seed B \(UUID().uuidString.prefix(6))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(firstNodeTitle),
                "note": .string("Seed node for edge update smoke."),
                "x": .number(180),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(secondNodeTitle),
                "note": .string("Seed node for edge update smoke."),
                "x": .number(460),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let firstNode = seededWorkspace.nodes.first(where: { $0.title == firstNodeTitle }),
          let secondNode = seededWorkspace.nodes.first(where: { $0.title == secondNodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed nodes were not created"])
    }

    let initialLabel = "Host Edge Update Seed \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(firstNode.id),
                "to_node_id": .string(secondNode.id),
                "relation_type": .string("reference"),
                "label": .string(initialLabel),
                "weakened": .bool(false),
                "broken": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let edgeWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let edge = edgeWorkspace.edges.first(where: { $0.label == initialLabel }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 2, userInfo: [NSLocalizedDescriptionKey: "seed edge was not created"])
    }

    let updatedLabel = "Host Edge Updated \(UUID().uuidString.prefix(8))"
    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.update"),
                "edge_id": .string(edge.id),
                "label": .string(updatedLabel),
                "source_url": .string("https://example.com/edge-updated"),
                "source_anchor_text": .string("Section 4.2"),
                "weakened": .bool(true),
                "broken": .bool(true),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "edge.updated")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(
        (dispatchResult.emittedEvents.first?
            .payload["result"]?.objectValue?["edge"]?.objectValue?["updated_at_ms"]?.numberValue ?? 0) > 1_000_000_000_000
    )
    #expect(updatedWorkspace.edges.count == initialEdgeCount + 1)
    #expect(
        updatedWorkspace.edges.contains {
            $0.id == edge.id &&
            $0.label == updatedLabel &&
            $0.sourceURL == "https://example.com/edge-updated" &&
            $0.sourceAnchorText == "Section 4.2" &&
            $0.weakened &&
            $0.broken
        }
    )
}

@Test
func hostBackedBridgeDispatchesEdgeDeleteIntoIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-edge-delete-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let initialEdgeCount = workspace.edges.count
    let firstNodeTitle = "Edge Delete Seed A \(UUID().uuidString.prefix(6))"
    let secondNodeTitle = "Edge Delete Seed B \(UUID().uuidString.prefix(6))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(firstNodeTitle),
                "note": .string("Seed node for edge delete smoke."),
                "x": .number(180),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(secondNodeTitle),
                "note": .string("Seed node for edge delete smoke."),
                "x": .number(460),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let firstNode = seededWorkspace.nodes.first(where: { $0.title == firstNodeTitle }),
          let secondNode = seededWorkspace.nodes.first(where: { $0.title == secondNodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed nodes were not created"])
    }

    let initialLabel = "Host Edge Delete Seed \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(firstNode.id),
                "to_node_id": .string(secondNode.id),
                "relation_type": .string("reference"),
                "label": .string(initialLabel),
                "weakened": .bool(false),
                "broken": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let edgeWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let edge = edgeWorkspace.edges.first(where: { $0.label == initialLabel }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 2, userInfo: [NSLocalizedDescriptionKey: "seed edge was not created"])
    }

    let correlationID = UUID().uuidString
    let dispatchResult = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.delete"),
                "edge_id": .string(edge.id),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)

    #expect(dispatchResult.accepted)
    #expect(dispatchResult.emittedEvents.first?.messageName == "edge.deleted")
    #expect(dispatchResult.emittedEvents.first?.correlationID == correlationID)
    #expect(updatedWorkspace.edges.count == initialEdgeCount)
    #expect(!updatedWorkspace.edges.contains(where: { $0.id == edge.id }))
}

@Test
func hostBackedBridgeStreamsWorldActionEventsFromIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-event-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let correlationID = UUID().uuidString
    let stream = await bridge.subscribe(
        to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
    )

    let eventTask = Task<KernelEnvelope?, Never> {
        var iterator = stream.makeAsyncIterator()
        while let event = await iterator.next() {
            if event.messageName == "event.stream.bootstrap" {
                continue
            }
            if event.payload["kind"]?.stringValue == "world.action",
               event.payload["payload"]?.objectValue?["name"]?.stringValue == "node.created",
               event.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == correlationID {
                return event
            }
        }
        return nil
    }

    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string("Host Event Node \(UUID().uuidString.prefix(8))"),
                "note": .string("Host-backed event stream smoke."),
                "x": .number(280),
                "y": .number(220),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
                "correlation_id": .string(correlationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let streamedEvent = await waitForStreamedEvent(eventTask, timeout: .seconds(5))

    #expect(streamedEvent?.messageName == "node.created")
    #expect(streamedEvent?.payload["kind"]?.stringValue == "world.action")
    #expect(streamedEvent?.payload["payload"]?.objectValue?["name"]?.stringValue == "node.created")
    #expect(streamedEvent?.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == correlationID)
}

@Test
func hostBackedBridgeStreamsEdgeMutationEventsFromIsolatedRuntimeRootsWhenBridgeHostIsAvailable() async throws {
    guard let hostURL = KernelBridgeHostLocator().locate() else {
        return
    }

    let fileManager = FileManager.default
    let tempRoot = fileManager.temporaryDirectory.appendingPathComponent(
        "swift-shell-host-edge-event-smoke-\(UUID().uuidString)",
        isDirectory: true
    )
    try fileManager.createDirectory(at: tempRoot, withIntermediateDirectories: true)
    defer { try? fileManager.removeItem(at: tempRoot) }

    let appDataDirectory = tempRoot.appendingPathComponent("appdata", isDirectory: true)
    try fileManager.createDirectory(at: appDataDirectory, withIntermediateDirectories: true)

    let bridge = ShellKernelBridgeClient(
        transport: ProcessBackedKernelTransport(
            hostURL: hostURL,
            fallback: PreviewKernelTransport(),
            configuration: ProcessTransportConfiguration(appDataDirectory: appDataDirectory.path)
        )
    )

    let workspace = try await bridge.queryWorkspaceGraph(workspaceID: nil)
    let firstNodeTitle = "Edge Event Seed A \(UUID().uuidString.prefix(6))"
    let secondNodeTitle = "Edge Event Seed B \(UUID().uuidString.prefix(6))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(firstNodeTitle),
                "note": .string("Seed node for edge event smoke."),
                "x": .number(180),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("node.create"),
                "workspace_id": .string(workspace.workspaceID),
                "node_type": .string("note"),
                "state": .string("open"),
                "title": .string(secondNodeTitle),
                "note": .string("Seed node for edge event smoke."),
                "x": .number(460),
                "y": .number(180),
                "w": .number(220),
                "h": .number(110),
                "is_focused": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let seededWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let firstNode = seededWorkspace.nodes.first(where: { $0.title == firstNodeTitle }),
          let secondNode = seededWorkspace.nodes.first(where: { $0.title == secondNodeTitle }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 1, userInfo: [NSLocalizedDescriptionKey: "seed nodes were not created"])
    }

    let initialLabel = "Host Edge Event Seed \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.create"),
                "workspace_id": .string(workspace.workspaceID),
                "from_node_id": .string(firstNode.id),
                "to_node_id": .string(secondNode.id),
                "relation_type": .string("reference"),
                "label": .string(initialLabel),
                "weakened": .bool(false),
                "broken": .bool(false),
            ],
            actorID: "swift-shell-smoke"
        )
    )
    let edgeWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    guard let edge = edgeWorkspace.edges.first(where: { $0.label == initialLabel }) else {
        throw NSError(domain: "SwiftShellSmokeTests", code: 2, userInfo: [NSLocalizedDescriptionKey: "seed edge was not created"])
    }

    let updateCorrelationID = UUID().uuidString
    let updateStream = await bridge.subscribe(
        to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
    )
    let updateEventTask = Task<KernelEnvelope?, Never> {
        var iterator = updateStream.makeAsyncIterator()
        while let event = await iterator.next() {
            if event.messageName == "event.stream.bootstrap" {
                continue
            }
            if event.payload["kind"]?.stringValue == "world.action",
               event.payload["payload"]?.objectValue?["name"]?.stringValue == "edge.updated",
               event.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == updateCorrelationID {
                return event
            }
        }
        return nil
    }

    let updatedLabel = "Host Edge Event Updated \(UUID().uuidString.prefix(8))"
    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.update"),
                "edge_id": .string(edge.id),
                "label": .string(updatedLabel),
                "weakened": .bool(false),
                "broken": .bool(false),
                "correlation_id": .string(updateCorrelationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let updateEvent = await waitForStreamedEvent(updateEventTask, timeout: .seconds(5))
    let updatedWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    #expect(updateEvent?.messageName == "edge.updated")
    #expect(updateEvent?.payload["payload"]?.objectValue?["name"]?.stringValue == "edge.updated")
    #expect(updateEvent?.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == updateCorrelationID)
    #expect(updatedWorkspace.edges.contains(where: { $0.id == edge.id && $0.label == updatedLabel }))

    let deleteCorrelationID = UUID().uuidString
    let deleteStream = await bridge.subscribe(
        to: KernelEventSubscription(streamName: "world.events", workspaceID: workspace.workspaceID)
    )
    let deleteEventTask = Task<KernelEnvelope?, Never> {
        var iterator = deleteStream.makeAsyncIterator()
        while let event = await iterator.next() {
            if event.messageName == "event.stream.bootstrap" {
                continue
            }
            if event.payload["kind"]?.stringValue == "world.action",
               event.payload["payload"]?.objectValue?["name"]?.stringValue == "edge.deleted",
               event.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == deleteCorrelationID {
                return event
            }
        }
        return nil
    }

    _ = try await bridge.dispatch(
        command: KernelEnvelope.worldAction(
            [
                "type": .string("edge.delete"),
                "edge_id": .string(edge.id),
                "correlation_id": .string(deleteCorrelationID),
            ],
            actorID: "swift-shell-smoke"
        )
    )

    let deleteEvent = await waitForStreamedEvent(deleteEventTask, timeout: .seconds(5))
    let finalWorkspace = try await bridge.queryWorkspaceGraph(workspaceID: workspace.workspaceID)
    #expect(deleteEvent?.messageName == "edge.deleted")
    #expect(deleteEvent?.payload["payload"]?.objectValue?["name"]?.stringValue == "edge.deleted")
    #expect(deleteEvent?.payload["payload"]?.objectValue?["correlation_id"]?.stringValue == deleteCorrelationID)
    #expect(!finalWorkspace.edges.contains(where: { $0.id == edge.id }))
}

private func waitForStreamedEvent(
    _ task: Task<KernelEnvelope?, Never>,
    timeout: Duration
) async -> KernelEnvelope? {
    await withTaskGroup(of: KernelEnvelope?.self) { group in
        group.addTask {
            await task.value
        }
        group.addTask {
            try? await Task.sleep(for: timeout)
            task.cancel()
            return nil
        }

        let result = await group.next() ?? nil
        group.cancelAll()
        task.cancel()
        return result
    }
}
