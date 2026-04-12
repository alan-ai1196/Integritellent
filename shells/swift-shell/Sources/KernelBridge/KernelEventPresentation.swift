import Foundation

public struct KernelEventPresentation: Sendable, Hashable {
    public var title: String
    public var subtitle: String
    public var detail: String?
    public var correlationID: String?
    public var channel: String?

    public init(event: KernelEnvelope) {
        let auditPayload = event.payload["payload"]?.objectValue
        let nestedContext = auditPayload?["context"]?.objectValue
        let nestedTarget = auditPayload?["target"]?.objectValue

        title = auditPayload?["name"]?.stringValue ?? event.messageName
        channel = event.payload["kind"]?.stringValue
        correlationID = auditPayload?["correlation_id"]?.stringValue ?? event.correlationID

        var subtitleParts: [String] = []
        subtitleParts.append(channel ?? event.kind.rawValue)

        if let entityType = nestedTarget?["entity_type"]?.stringValue {
            if let entityID = nestedTarget?["entity_id"]?.stringValue, !entityID.isEmpty {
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
}
