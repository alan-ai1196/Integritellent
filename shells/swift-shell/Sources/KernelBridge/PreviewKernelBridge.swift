import Foundation

public actor PreviewKernelTransport: FlatKernelBridgeTransport {
    public nonisolated let boundaryDescriptor = KernelBridgeBoundaryDescriptor(
        transportKind: "preview-flat-transport",
        contractVersion: "swift-shell-bootstrap-1",
        notes: "Preview-only transport. Replace with a flat contract / C ABI seam before any production engine binding."
    )

    private let workspace: WorkspaceGraphSnapshot
    private let capabilities: [CapabilityDescriptor]
    private var continuations: [UUID: AsyncStream<KernelEnvelope>.Continuation] = [:]

    public init(
        workspace: WorkspaceGraphSnapshot = .bootstrap,
        capabilities: [CapabilityDescriptor] = [
            CapabilityDescriptor(
                id: "cap.fetch",
                name: "builtin.fetch",
                kind: "network.fetch",
                summary: "URLSession-backed fetch capability surface."
            ),
            CapabilityDescriptor(
                id: "cap.graph.render",
                name: "builtin.graph.render",
                kind: "graph.render",
                summary: "Graph canvas projection surface."
            ),
            CapabilityDescriptor(
                id: "cap.llm.invoke",
                name: "builtin.llm.invoke",
                kind: "llm.invoke",
                summary: "External LLM provider invocation surface."
            ),
        ]
    ) {
        self.workspace = workspace
        self.capabilities = capabilities
    }

    public func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot {
        workspace
    }

    public func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor] {
        guard !ids.isEmpty else { return capabilities }
        return capabilities.filter { ids.contains($0.id) }
    }

    public func queryTemplateRegistry(_ query: TemplateRegistryQuery?) async throws -> TemplateRegistryCatalog {
        .preview
    }

    public func exportTemplate(_ request: TemplateExportRequest) async throws -> TemplateExportOperationResult {
        TemplateExportOperationResult(
            outputDir: "preview://templates",
            zipPath: "preview://templates/\(request.name).integritellent-template.zip",
            readmePath: "preview://templates/README_share.md",
            shareCardPath: "preview://templates/share_card.txt",
            templateKind: "template_release_projection",
            templatePromotionState: request.templatePromotionState,
            sourceWorkspaceRef: request.sourceWorkspaceRef ?? request.workspaceID,
            sourceAssetRef: request.sourceAssetRef,
            sourceRevisionRef: request.sourceRevisionRef,
            narrativeRefs: ["README_share.md", "share_card.txt"]
        )
    }

    public func importTemplate(_ request: TemplateImportRequest) async throws -> TemplateImportOperationResult {
        TemplateImportOperationResult(
            workspaceID: "workspace.preview.imported",
            workspaceRoot: "preview://workspaces/imported",
            importedContentTypes: request.selectedContentTypes,
            sourceWorkspaceRef: "template.getting-started",
            sourceAssetRef: nil,
            sourceRevisionRef: nil,
            templatePromotionState: "published",
            narrativeRefs: ["README_share.md", "share_card.txt"],
            readmeRef: "README_share.md",
            shareCardRef: "share_card.txt",
            readmePath: "preview://templates/README_share.md",
            shareCardPath: "preview://templates/share_card.txt"
        )
    }

    public func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult {
        let event = KernelEnvelope(
            kind: .event,
            messageName: "shell.bridge.command.accepted",
            source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-preview"),
            actor: command.actor,
            context: command.context,
            target: command.target,
            payload: [
                "command_name": .string(command.messageName),
                "accepted": .bool(true),
            ],
            meta: [
                "preview_transport": .bool(true),
            ],
            correlationID: command.correlationID ?? command.messageID,
            causationID: command.messageID
        )

        publish(event)

        return KernelDispatchResult(
            accepted: true,
            message: "Preview bridge accepted \(command.messageName).",
            emittedEvents: [event]
        )
    }

    public func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream {
        let streamID = UUID()
        return KernelEventStream { continuation in
            Task {
                await self.attachContinuation(continuation, id: streamID)
                continuation.yield(
                    KernelEnvelope(
                        kind: .event,
                        messageName: "world.events.bootstrap",
                        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-preview"),
                        actor: KernelEnvelopeActor(actorType: "system", actorID: "preview"),
                        context: [
                            "workspace_id": subscription.workspaceID.map(JSONValue.string) ?? .string(self.workspace.workspaceID),
                        ],
                        payload: [
                            "workspace_title": .string(self.workspace.workspaceTitle),
                            "event_stream": .string(subscription.streamName),
                        ],
                        meta: [
                            "preview_transport": .bool(true),
                        ]
                    )
                )
            }
        }
    }

    private func attachContinuation(_ continuation: AsyncStream<KernelEnvelope>.Continuation, id: UUID) {
        continuation.onTermination = { @Sendable _ in
            Task { await self.detachContinuation(id: id) }
        }
        continuations[id] = continuation
    }

    private func detachContinuation(id: UUID) {
        continuations.removeValue(forKey: id)
    }

    private func publish(_ event: KernelEnvelope) {
        for continuation in continuations.values {
            continuation.yield(event)
        }
    }
}
