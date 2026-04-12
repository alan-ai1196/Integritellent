import Foundation

public struct KernelEventPresentation: Sendable, Hashable {
    public var title: String
    public var subtitle: String
    public var detail: String?
    public var correlationID: String?
    public var channel: String?
    public var entityType: String?
    public var entityID: String?

    public init(event: KernelEnvelope) {
        let auditPayload = event.payload["payload"]?.objectValue
        let nestedContext = auditPayload?["context"]?.objectValue
        let nestedTarget = auditPayload?["target"]?.objectValue

        title = auditPayload?["name"]?.stringValue ?? event.messageName
        channel = event.payload["kind"]?.stringValue
        correlationID = auditPayload?["correlation_id"]?.stringValue ?? event.correlationID
        entityType = nestedTarget?["entity_type"]?.stringValue
        entityID = nestedTarget?["entity_id"]?.stringValue

        var subtitleParts: [String] = []
        subtitleParts.append(channel ?? event.kind.rawValue)

        if let entityType {
            if let entityID, !entityID.isEmpty {
                subtitleParts.append("\(entityType) \(entityID)")
            } else {
                subtitleParts.append(entityType)
            }
        }

        if let correlationID, !correlationID.isEmpty {
            subtitleParts.append("corr \(correlationID)")
        }

        subtitle = subtitleParts.joined(separator: " • ")

        if let workspaceID = nestedContext?["workspace_id"]?.stringValue ?? event.context["workspace_id"]?.stringValue,
           !workspaceID.isEmpty {
            detail = "workspace \(workspaceID)"
        } else {
            detail = event.payload["ts"]?.stringValue
        }
    }

    public var statusSummary: String {
        var parts: [String] = [title]
        if let entityType {
            if let entityID, !entityID.isEmpty {
                parts.append("\(entityType) \(entityID)")
            } else {
                parts.append(entityType)
            }
        }
        if let correlationID, !correlationID.isEmpty {
            parts.append("corr \(correlationID)")
        }
        if let detail, !detail.isEmpty {
            parts.append(detail)
        }
        return parts.joined(separator: " • ")
    }

    public var shouldAcknowledgeInStatusLine: Bool {
        channel == "world.action" || title == "bridge.host.error"
    }

    public static func recentAcknowledgedEvents(
        from events: [KernelEnvelope],
        limit: Int
    ) -> [KernelEventPresentation] {
        events
            .map(KernelEventPresentation.init(event:))
            .filter(\.shouldAcknowledgeInStatusLine)
            .prefix(max(limit, 0))
            .map { $0 }
    }

    public static func recentAcknowledgedEvents(
        from events: [KernelEnvelope],
        matchingEntityType entityType: String,
        entityID: String,
        limit: Int
    ) -> [KernelEventPresentation] {
        recentAcknowledgedEvents(from: events, limit: events.count)
            .filter { $0.entityType == entityType && $0.entityID == entityID }
            .prefix(max(limit, 0))
            .map { $0 }
    }
}

public struct KernelActivitySummary: Sendable, Hashable {
    public var acknowledgedEventCount: Int
    public var latestEvent: KernelEventPresentation?

    public init(events: [KernelEnvelope]) {
        let acknowledged = KernelEventPresentation.recentAcknowledgedEvents(
            from: events,
            limit: events.count
        )
        acknowledgedEventCount = acknowledged.count
        latestEvent = acknowledged.first
    }
}
