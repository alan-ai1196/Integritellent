import Foundation

public struct KernelBridgeHostLocator: Sendable {
    public init() {}

    public func locate() -> URL? {
        let environment = ProcessInfo.processInfo.environment
        if let explicit = environment["INTEGRITELLENT_SWIFT_SHELL_BRIDGE_HOST"], !explicit.isEmpty {
            let explicitURL = URL(fileURLWithPath: explicit)
            if FileManager.default.isExecutableFile(atPath: explicitURL.path) {
                return explicitURL
            }
        }

        let currentDirectory = URL(fileURLWithPath: FileManager.default.currentDirectoryPath, isDirectory: true)
        for root in candidateRoots(from: currentDirectory) {
            for relativePath in candidateHostRelativePaths {
                let candidate = relativePath.reduce(root) { partial, component in
                    partial.appending(path: component, directoryHint: .notDirectory)
                }
                if FileManager.default.isExecutableFile(atPath: candidate.path) {
                    return candidate
                }
            }
        }

        return nil
    }

    private var candidateHostRelativePaths: [[String]] {
        [
            ["out", "build-swift-shell", "bin", "Release", "IntegritellentSwiftShellBridgeHost"],
            ["out", "build-swift-shell", "bin", "Debug", "IntegritellentSwiftShellBridgeHost"],
            ["out", "ninja-debug-swift-shell", "bin", "Debug", "IntegritellentSwiftShellBridgeHost"],
            ["out", "ninja-debug-swift-shell", "bin", "Release", "IntegritellentSwiftShellBridgeHost"],
        ]
    }

    private func candidateRoots(from start: URL) -> [URL] {
        var roots: [URL] = []
        var current = start
        for _ in 0..<6 {
            roots.append(current)
            let next = current.deletingLastPathComponent()
            if next == current { break }
            current = next
        }
        return roots
    }
}

public struct ProcessTransportConfiguration: Sendable, Hashable {
    public var workspaceDatabasePath: String?
    public var templatesDirectory: String?
    public var appDataDirectory: String?

    public init(
        workspaceDatabasePath: String? = nil,
        templatesDirectory: String? = nil,
        appDataDirectory: String? = nil
    ) {
        self.workspaceDatabasePath = workspaceDatabasePath
        self.templatesDirectory = templatesDirectory
        self.appDataDirectory = appDataDirectory
    }

    public static func fromEnvironment(_ environment: [String: String]) -> ProcessTransportConfiguration {
        ProcessTransportConfiguration(
            workspaceDatabasePath: normalizedEnvironmentPath(environment["INTEGRITELLENT_SWIFT_SHELL_WORKSPACE_DB"]),
            templatesDirectory: normalizedEnvironmentPath(environment["INTEGRITELLENT_SWIFT_SHELL_TEMPLATES_DIR"]),
            appDataDirectory: normalizedEnvironmentPath(environment["INTEGRITELLENT_SWIFT_SHELL_APPDATA_DIR"])
        )
    }

    public var templateRegistryQuery: TemplateRegistryQuery? {
        TemplateRegistryQuery(
            templatesDirectory: templatesDirectory,
            appDataDirectory: appDataDirectory
        ).merged(over: nil)
    }

    public var effectiveWorkspaceDatabasePath: String? {
        if let workspaceDatabasePath {
            return workspaceDatabasePath
        }
        guard let appDataDirectory else {
            return nil
        }
        return URL(fileURLWithPath: appDataDirectory, isDirectory: true)
            .appending(path: "workspace", directoryHint: .isDirectory)
            .appending(path: "integritellent.db")
            .path
    }
}

private func normalizedEnvironmentPath(_ value: String?) -> String? {
    guard let trimmed = value?.trimmingCharacters(in: .whitespacesAndNewlines), !trimmed.isEmpty else {
        return nil
    }
    return trimmed
}

public struct BridgeHostRequest: Sendable, Codable {
    public var operation: String
    public var workspaceID: String?
    public var dbPath: String?
    public var params: [String: JSONValue]?
    public var action: [String: JSONValue]?

    enum CodingKeys: String, CodingKey {
        case operation
        case workspaceID = "workspace_id"
        case dbPath = "db_path"
        case params
        case action
    }
}

public struct BridgeHostResponse: Sendable, Codable {
    public var ok: Bool
    public var operation: String?
    public var payload: JSONValue?
    public var errorCode: Int?
    public var error: String?

    enum CodingKeys: String, CodingKey {
        case ok
        case operation
        case payload
        case errorCode = "error_code"
        case error
    }
}

public struct ProcessBackedKernelTransport: FlatKernelBridgeTransport {
    public let boundaryDescriptor = KernelBridgeBoundaryDescriptor(
        transportKind: "subprocess-flat-transport",
        contractVersion: "swift-shell-bridge-host-1",
        notes: "Uses an explicit bridge-host subprocess for shared query surfaces and falls back to preview transport where mutation transport is still not real."
    )

    private let hostURL: URL
    private let fallback: any FlatKernelBridgeTransport
    private let configuration: ProcessTransportConfiguration

    public init(
        hostURL: URL,
        fallback: any FlatKernelBridgeTransport,
        configuration: ProcessTransportConfiguration = ProcessTransportConfiguration()
    ) {
        self.hostURL = hostURL
        self.fallback = fallback
        self.configuration = configuration
    }

    public func queryWorkspaceGraph(workspaceID: String?) async throws -> WorkspaceGraphSnapshot {
        let response = try runHost(
            BridgeHostRequest(
                operation: "query-world-state",
                workspaceID: workspaceID,
                dbPath: configuration.effectiveWorkspaceDatabasePath,
                params: nil
            )
        )

        guard let payload = response.payload?.objectValue,
              let envelope = payload["payload"]?.objectValue else {
            throw ProcessTransportError.invalidPayload("world-state response was missing payload.")
        }

        let snapshot = mapWorkspaceSnapshot(from: envelope)
        if snapshot.workspaceID == "workspace.none",
           (envelope["payload"]?.objectValue?["workspaces"]?.arrayValue ?? []).isEmpty {
            let bootstrapResponse = try runHost(
                BridgeHostRequest(
                    operation: "ensure-bootstrap-workspace",
                    workspaceID: nil,
                    dbPath: configuration.effectiveWorkspaceDatabasePath,
                    params: nil
                )
            )
            guard let bootstrapPayload = bootstrapResponse.payload?.objectValue else {
                throw ProcessTransportError.invalidPayload("bootstrap workspace response was missing payload.")
            }
            return mapWorkspaceSnapshot(from: bootstrapPayload)
        }

        return snapshot
    }

    public func dispatch(command: KernelEnvelope) async throws -> KernelDispatchResult {
        guard command.messageName == "world.action.apply",
              let action = command.payload["action"]?.objectValue else {
            return try await fallback.dispatch(command: command)
        }

        let response = try runHost(
            BridgeHostRequest(
                operation: "apply-world-action",
                workspaceID: action["workspace_id"]?.stringValue,
                dbPath: configuration.effectiveWorkspaceDatabasePath,
                params: [
                    "appdata_dir": configuration.appDataDirectory.map(JSONValue.string) ?? .null,
                ],
                action: action
            )
        )

        guard let payload = response.payload?.objectValue,
              let commandEnvelopeObject = payload["command_envelope"]?.objectValue else {
            throw ProcessTransportError.invalidPayload("apply-world-action response was missing command_envelope.")
        }

        let commandEnvelope = try mapEnvelope(from: commandEnvelopeObject)
        let eventEnvelope = try payload["event_envelope"]?.objectValue.map(mapEnvelope)
        let accepted = commandEnvelope.payload["ok"]?.boolValue ?? true
        let message = commandEnvelope.messageName

        return KernelDispatchResult(
            accepted: accepted,
            message: accepted ? "\(message) accepted by bridge host." : "\(message) rejected by bridge host.",
            emittedEvents: eventEnvelope.map { [$0] } ?? []
        )
    }

    public func subscribe(to subscription: KernelEventSubscription) async -> KernelEventStream {
        let hostURL = self.hostURL
        let configuration = self.configuration

        return KernelEventStream { continuation in
            let pollTask = Task<Void, Never> {
                var cursor: Double = 0

                let encoder = JSONEncoder()
                let decoder = JSONDecoder()

                while !Task.isCancelled {
                    do {
                        let request = BridgeHostRequest(
                            operation: "poll-event-stream",
                            workspaceID: nil,
                            dbPath: nil,
                            params: [
                                "cursor": .number(cursor),
                                "limit": .number(20),
                                "include_world_events": .bool(true),
                                "include_agent_events": .bool(true),
                                "appdata_dir": configuration.appDataDirectory.map(JSONValue.string) ?? .null,
                            ]
                        )
                        let response = try Self.runHost(
                            request,
                            hostURL: hostURL,
                            encoder: encoder,
                            decoder: decoder
                        )

                        if let envelope = response.payload?.objectValue,
                           let streamPayload = envelope["payload"]?.objectValue {
                            cursor = streamPayload["next_cursor"]?.numberValue ?? cursor
                            let rawEvents = streamPayload["events"]?.arrayValue ?? []
                            for rawEvent in rawEvents {
                                guard let entry = rawEvent.objectValue?["entry"]?.objectValue else { continue }
                                let nestedEnvelope = entry["payload"]?.objectValue
                                continuation.yield(
                                    KernelEnvelope(
                                        kind: .event,
                                        messageName: nestedEnvelope?["name"]?.stringValue ?? entry["type"]?.stringValue ?? entry["event_type"]?.stringValue ?? entry["kind"]?.stringValue ?? "event.stream.item",
                                        source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                                        actor: KernelEnvelopeActor(actorType: "system", actorID: "event-stream"),
                                        context: [
                                            "workspace_id": nestedEnvelope?["context"]?.objectValue?["workspace_id"] ?? subscription.workspaceID.map(JSONValue.string) ?? .null,
                                        ],
                                        payload: entry,
                                        meta: [
                                            "transport": .string("subprocess-flat-transport"),
                                        ]
                                    )
                                )
                            }
                        }
                    } catch {
                        continuation.yield(
                            KernelEnvelope(
                                kind: .event,
                                messageName: "bridge.host.error",
                                source: KernelEnvelopeSource(kind: "bridge", id: "swift-shell-bridge-host"),
                                actor: KernelEnvelopeActor(actorType: "system", actorID: "bridge-host"),
                                payload: [
                                    "message": .string(error.localizedDescription),
                                ],
                                meta: [
                                    "transport": .string("subprocess-flat-transport"),
                                ]
                            )
                        )
                    }

                    try? await Task.sleep(for: .seconds(1))
                }
            }

            continuation.onTermination = { @Sendable _ in
                pollTask.cancel()
            }
        }
    }

    public func lookupCapabilities(ids: [String]) async throws -> [CapabilityDescriptor] {
        let response = try runHost(
            BridgeHostRequest(
                operation: "list-capabilities",
                workspaceID: nil,
                dbPath: nil,
                params: [
                    "actor": .string("local_user"),
                ]
            )
        )

        guard let payload = response.payload?.objectValue,
              let items = payload["items"]?.arrayValue else {
            throw ProcessTransportError.invalidPayload("capability registry response was missing items.")
        }

        return items.compactMap { item in
            guard let object = item.objectValue else { return nil }
            let capabilityID = object["capability_id"]?.stringValue ?? object["id"]?.stringValue ?? "unknown.capability"
            let displayName = object["display_name"]?.stringValue ?? capabilityID
            let kind = object["category"]?.stringValue ?? object["provider_kind"]?.stringValue ?? "builtin"
            let summary = object["description"]?.stringValue ?? "Capability surfaced through the shared registry."
            guard ids.isEmpty || ids.contains(capabilityID) else { return nil }
            return CapabilityDescriptor(id: capabilityID, name: displayName, kind: kind, summary: summary)
        }
    }

    public func queryTemplateRegistry(_ query: TemplateRegistryQuery?) async throws -> TemplateRegistryCatalog {
        let effectiveQuery = query?.merged(over: configuration.templateRegistryQuery) ?? configuration.templateRegistryQuery
        let response = try runHost(
            BridgeHostRequest(
                operation: "list-template-registry",
                workspaceID: nil,
                dbPath: nil,
                params: [
                    "templates_dir": effectiveQuery?.templatesDirectory.map(JSONValue.string) ?? .null,
                    "appdata_dir": effectiveQuery?.appDataDirectory.map(JSONValue.string) ?? .null,
                ]
            )
        )

        guard let payload = response.payload?.objectValue else {
            throw ProcessTransportError.invalidPayload("template registry response was missing payload.")
        }

        return TemplateRegistryCatalog(
            builtIn: mapTemplateEntries(payload["built_in"]?.arrayValue ?? []),
            user: mapTemplateEntries(payload["user"]?.arrayValue ?? [])
        )
    }

    public func exportTemplate(_ request: TemplateExportRequest) async throws -> TemplateExportOperationResult {
        let response = try runHost(
            BridgeHostRequest(
                operation: "export-template-safe",
                workspaceID: request.workspaceID,
                dbPath: request.databasePath ?? configuration.effectiveWorkspaceDatabasePath,
                params: [
                    "workspace_id": .string(request.workspaceID),
                    "name": .string(request.name),
                    "description": .string(request.description),
                    "source_asset_ref": request.sourceAssetRef.map(JSONValue.string) ?? .null,
                    "source_revision_ref": request.sourceRevisionRef.map(JSONValue.string) ?? .null,
                    "source_workspace_ref": request.sourceWorkspaceRef.map(JSONValue.string) ?? .null,
                    "template_promotion_state": .string(request.templatePromotionState),
                    "out_dir": request.outputDirectory.map(JSONValue.string) ?? .null,
                    "appdata_dir": configuration.appDataDirectory.map(JSONValue.string) ?? .null,
                    "target_user_template_library": .bool(request.targetUserTemplateLibrary),
                ]
            )
        )

        guard let payload = response.payload?.objectValue else {
            throw ProcessTransportError.invalidPayload("template export response was missing payload.")
        }

        return TemplateExportOperationResult(
            outputDir: payload["output_dir"]?.stringValue ?? "",
            zipPath: payload["zip_path"]?.stringValue ?? "",
            readmePath: payload["readme_path"]?.stringValue ?? "",
            shareCardPath: payload["share_card_path"]?.stringValue ?? "",
            templateKind: payload["template_kind"]?.stringValue ?? "template_release_projection",
            templatePromotionState: payload["template_promotion_state"]?.stringValue,
            sourceWorkspaceRef: payload["source_workspace_ref"]?.stringValue,
            sourceAssetRef: payload["source_asset_ref"]?.stringValue,
            sourceRevisionRef: payload["source_revision_ref"]?.stringValue,
            narrativeRefs: payload["narrative_refs"]?.arrayValue?.compactMap(\.stringValue) ?? []
        )
    }

    public func importTemplate(_ request: TemplateImportRequest) async throws -> TemplateImportOperationResult {
        let response = try runHost(
            BridgeHostRequest(
                operation: "import-template-safe",
                workspaceID: nil,
                dbPath: configuration.effectiveWorkspaceDatabasePath,
                params: [
                    "zip_path": .string(request.zipPath),
                    "selected_content_types": .array(request.selectedContentTypes.map(JSONValue.string)),
                    "appdata_dir": (request.appDataDirectory ?? configuration.appDataDirectory).map(JSONValue.string) ?? .null,
                ]
            )
        )

        guard let payload = response.payload?.objectValue else {
            throw ProcessTransportError.invalidPayload("template import response was missing payload.")
        }

        return TemplateImportOperationResult(
            workspaceID: payload["workspace_id"]?.stringValue ?? "",
            workspaceRoot: payload["workspace_root"]?.stringValue ?? "",
            importedContentTypes: payload["imported_content_types"]?.arrayValue?.compactMap(\.stringValue) ?? [],
            sourceWorkspaceRef: payload["source_workspace_ref"]?.stringValue,
            sourceAssetRef: payload["source_asset_ref"]?.stringValue,
            sourceRevisionRef: payload["source_revision_ref"]?.stringValue,
            templatePromotionState: payload["template_promotion_state"]?.stringValue,
            narrativeRefs: payload["narrative_refs"]?.arrayValue?.compactMap(\.stringValue) ?? [],
            readmeRef: payload["readme_ref"]?.stringValue,
            shareCardRef: payload["share_card_ref"]?.stringValue,
            readmePath: payload["readme_path"]?.stringValue,
            shareCardPath: payload["share_card_path"]?.stringValue
        )
    }

    private func runHost(_ request: BridgeHostRequest) throws -> BridgeHostResponse {
        try Self.runHost(request, hostURL: hostURL, encoder: JSONEncoder(), decoder: JSONDecoder())
    }

    static func runHost(
        _ request: BridgeHostRequest,
        hostURL: URL,
        encoder: JSONEncoder,
        decoder: JSONDecoder
    ) throws -> BridgeHostResponse {
        let process = Process()
        process.executableURL = hostURL

        let stdinPipe = Pipe()
        let outputDirectory = FileManager.default.temporaryDirectory
            .appendingPathComponent("swift-shell-bridge-\(UUID().uuidString)", isDirectory: true)
        try FileManager.default.createDirectory(at: outputDirectory, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: outputDirectory) }

        let stdoutURL = outputDirectory.appendingPathComponent("stdout.json")
        let stderrURL = outputDirectory.appendingPathComponent("stderr.txt")
        _ = FileManager.default.createFile(atPath: stdoutURL.path, contents: nil)
        _ = FileManager.default.createFile(atPath: stderrURL.path, contents: nil)
        let stdoutFile = try FileHandle(forWritingTo: stdoutURL)
        let stderrFile = try FileHandle(forWritingTo: stderrURL)
        var stdoutFileClosed = false
        var stderrFileClosed = false
        defer {
            if !stdoutFileClosed {
                try? stdoutFile.close()
            }
            if !stderrFileClosed {
                try? stderrFile.close()
            }
        }

        process.standardInput = stdinPipe
        process.standardOutput = stdoutFile
        process.standardError = stderrFile

        try process.run()
        let requestData = try encoder.encode(request)
        stdinPipe.fileHandleForWriting.write(requestData)
        try stdinPipe.fileHandleForWriting.close()

        process.waitUntilExit()

        try stdoutFile.close()
        stdoutFileClosed = true
        try stderrFile.close()
        stderrFileClosed = true

        let stdoutData = try Data(contentsOf: stdoutURL)
        let stderrData = try Data(contentsOf: stderrURL)

        guard process.terminationStatus == 0 else {
            let stderrText = String(data: stderrData, encoding: .utf8) ?? "bridge host failed"
            throw ProcessTransportError.hostExited(process.terminationStatus, stderrText)
        }

        let response = try decoder.decode(BridgeHostResponse.self, from: stdoutData)
        guard response.ok else {
            throw ProcessTransportError.hostRejected(response.errorCode ?? 500, response.error ?? "bridge host error")
        }
        return response
    }

    private func mapWorkspaceSnapshot(from envelope: [String: JSONValue]) -> WorkspaceGraphSnapshot {
        let payload = envelope["payload"]?.objectValue ?? [:]
        let workspaceID = payload["workspace_id"]?.stringValue
        let workspaces = payload["workspaces"]?.arrayValue ?? []
        let title = workspaces
            .compactMap(\.objectValue)
            .first(where: { $0["workspace_id"]?.stringValue == workspaceID })?["name"]?.stringValue
            ?? workspaces.first?.objectValue?["name"]?.stringValue
            ?? "No Workspace"

        let nodes = (payload["nodes"]?.arrayValue ?? []).compactMap { nodeValue -> NodeDescriptor? in
            guard let node = nodeValue.objectValue,
                  let nodeID = node["node_id"]?.stringValue else {
                return nil
            }

            return NodeDescriptor(
                id: nodeID,
                title: node["title"]?.stringValue ?? node["node_type"]?.stringValue ?? nodeID,
                kind: node["node_type"]?.stringValue ?? "node",
                url: node["url"]?.stringValue,
                note: node["note"]?.stringValue,
                color: node["color"]?.stringValue,
                position: GraphPoint(
                    x: node["x"]?.numberValue ?? 0,
                    y: node["y"]?.numberValue ?? 0
                ),
                size: GraphPoint(
                    x: node["w"]?.numberValue ?? 180,
                    y: node["h"]?.numberValue ?? 88
                ),
                capabilityIDs: []
            )
        }

        let edges = (payload["edges"]?.arrayValue ?? []).compactMap { edgeValue -> EdgeDescriptor? in
            guard let edge = edgeValue.objectValue,
                  let edgeID = edge["edge_id"]?.stringValue,
                  let fromNodeID = edge["from_node_id"]?.stringValue,
                  let toNodeID = edge["to_node_id"]?.stringValue else {
                return nil
            }

            return EdgeDescriptor(
                id: edgeID,
                fromNodeID: fromNodeID,
                toNodeID: toNodeID,
                kind: edge["relation_type"]?.stringValue ?? "reference",
                label: edge["label"]?.stringValue ?? edge["relation_type"]?.stringValue ?? "edge",
                sourceURL: edge["source_url"]?.stringValue,
                sourceAnchorText: edge["source_anchor_text"]?.stringValue,
                weakened: edge["weakened"]?.boolValue ?? false,
                broken: edge["broken"]?.boolValue ?? false
            )
        }

        return WorkspaceGraphSnapshot(
            workspaceID: workspaceID ?? "workspace.none",
            workspaceTitle: title,
            nodes: nodes,
            edges: edges
        )
    }

    private func mapEnvelope(from object: [String: JSONValue]) throws -> KernelEnvelope {
        let kind = KernelEnvelopeKind(rawValue: object["message_type"]?.stringValue ?? "") ?? .event
        let sourceObject = object["source"]?.objectValue ?? [:]
        let actorObject = object["actor"]?.objectValue ?? [:]

        let timestamp: Date = {
            if let raw = object["timestamp"]?.stringValue {
                return ISO8601DateFormatter().date(from: raw) ?? .now
            }
            return .now
        }()

        return KernelEnvelope(
            kind: kind,
            messageID: object["message_id"]?.stringValue ?? UUID().uuidString,
            messageName: object["name"]?.stringValue ?? "unknown",
            timestamp: timestamp,
            source: KernelEnvelopeSource(
                kind: sourceObject["kind"]?.stringValue ?? "unknown",
                id: sourceObject["id"]?.stringValue ?? "unknown"
            ),
            actor: KernelEnvelopeActor(
                actorType: actorObject["actor_type"]?.stringValue ?? "system",
                actorID: actorObject["actor_id"]?.stringValue ?? "unknown"
            ),
            context: object["context"]?.objectValue ?? [:],
            target: object["target"]?.objectValue ?? [:],
            payload: object["payload"]?.objectValue ?? [:],
            meta: object["meta"]?.objectValue ?? [:],
            correlationID: object["correlation_id"]?.stringValue,
            causationID: object["causation_id"]?.stringValue
        )
    }

    private func mapTemplateEntries(_ values: [JSONValue]) -> [TemplateRegistryEntry] {
        values.compactMap { value in
            guard let object = value.objectValue else { return nil }
            return TemplateRegistryEntry(
                id: object["id"]?.stringValue ?? UUID().uuidString,
                name: object["name"]?.stringValue ?? "Template",
                description: object["description"]?.stringValue,
                tabCount: Int(object["tab_count"]?.numberValue ?? 0),
                paneCount: Int(object["pane_count"]?.numberValue ?? 0),
                templateKind: object["template_kind"]?.stringValue ?? "template_release_projection",
                templatePromotionState: object["template_promotion_state"]?.stringValue ?? "candidate",
                sourceAssetRef: object["source_asset_ref"]?.stringValue,
                sourceRevisionRef: object["source_revision_ref"]?.stringValue,
                sourceWorkspaceRef: object["source_workspace_ref"]?.stringValue,
                narrativeRefs: object["narrative_refs"]?.arrayValue?.compactMap(\.stringValue) ?? [],
                included: TemplateRegistryIncludes(
                    urls: object["included"]?.objectValue?["urls"]?.boolValue ?? false,
                    scroll: object["included"]?.objectValue?["scroll"]?.boolValue ?? false,
                    screenshot: object["included"]?.objectValue?["screenshot"]?.boolValue ?? false,
                    mhtml: object["included"]?.objectValue?["mhtml"]?.boolValue ?? false
                ),
                zipPath: object["zip_path"]?.stringValue ?? "",
                folderPath: object["folder_path"]?.stringValue ?? "",
                readmePath: object["readme_path"]?.stringValue,
                shareCardPath: object["share_card_path"]?.stringValue,
                source: object["source"]?.stringValue ?? "unknown"
            )
        }
    }
}

public enum ProcessTransportError: LocalizedError {
    case invalidPayload(String)
    case hostExited(Int32, String)
    case hostRejected(Int, String)

    public var errorDescription: String? {
        switch self {
        case .invalidPayload(let message):
            return message
        case .hostExited(let code, let stderr):
            return "Bridge host exited with code \(code): \(stderr)"
        case .hostRejected(_, let message):
            return message
        }
    }
}
