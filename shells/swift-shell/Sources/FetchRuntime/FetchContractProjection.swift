import Foundation
import KernelBridge

public struct FetchProjectionContext: Sendable, Hashable {
    public var workspaceID: String
    public var actorID: String
    public var sourceID: String

    public init(workspaceID: String, actorID: String, sourceID: String = "swift-shell.fetch") {
        self.workspaceID = workspaceID
        self.actorID = actorID
        self.sourceID = sourceID
    }
}

public enum FetchContractProjection {
    public static func completedEvent(
        request: FetchRequest,
        response: FetchResponse,
        context: FetchProjectionContext
    ) -> KernelEnvelope {
        KernelEnvelope(
            kind: .event,
            messageName: "fetch.response.completed",
            source: KernelEnvelopeSource(kind: "shell", id: context.sourceID),
            actor: KernelEnvelopeActor(actorType: "local_user", actorID: context.actorID),
            context: [
                "workspace_id": .string(context.workspaceID),
                "request_id": .string(request.id),
            ],
            target: [
                "url": .string(request.url.absoluteString),
            ],
            payload: response.makeKernelPayload(),
            meta: [
                "transport": .string("urlsession"),
            ]
        )
    }

    public static func chunkEvent(
        request: FetchRequest,
        chunkSize: Int,
        context: FetchProjectionContext
    ) -> KernelEnvelope {
        KernelEnvelope(
            kind: .event,
            messageName: "fetch.response.chunk",
            source: KernelEnvelopeSource(kind: "shell", id: context.sourceID),
            actor: KernelEnvelopeActor(actorType: "local_user", actorID: context.actorID),
            context: [
                "workspace_id": .string(context.workspaceID),
                "request_id": .string(request.id),
            ],
            target: [
                "url": .string(request.url.absoluteString),
            ],
            payload: [
                "chunk_size": .number(Double(chunkSize)),
            ],
            meta: [
                "transport": .string("urlsession"),
            ]
        )
    }
}
