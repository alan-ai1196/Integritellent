import Foundation

public struct KernelBridgeBoundaryDescriptor: Sendable, Hashable, Codable {
    public var transportKind: String
    public var contractVersion: String
    public var notes: String

    public init(transportKind: String, contractVersion: String, notes: String) {
        self.transportKind = transportKind
        self.contractVersion = contractVersion
        self.notes = notes
    }
}

public struct KernelBridgeCodec: Sendable {
    private let encoder: JSONEncoder
    private let decoder: JSONDecoder

    public init() {
        let encoder = JSONEncoder()
        encoder.dateEncodingStrategy = .iso8601
        self.encoder = encoder

        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        self.decoder = decoder
    }

    public func encodeEnvelope(_ envelope: KernelEnvelope) throws -> Data {
        try encoder.encode(envelope)
    }

    public func decodeEnvelope(from data: Data) throws -> KernelEnvelope {
        try decoder.decode(KernelEnvelope.self, from: data)
    }

    public func encodeWorkspace(_ workspace: WorkspaceGraphSnapshot) throws -> Data {
        try encoder.encode(workspace)
    }

    public func decodeWorkspace(from data: Data) throws -> WorkspaceGraphSnapshot {
        try decoder.decode(WorkspaceGraphSnapshot.self, from: data)
    }

    public func encodeCapabilities(_ capabilities: [CapabilityDescriptor]) throws -> Data {
        try encoder.encode(capabilities)
    }

    public func decodeCapabilities(from data: Data) throws -> [CapabilityDescriptor] {
        try decoder.decode([CapabilityDescriptor].self, from: data)
    }

    public func encodeDispatchResult(_ result: KernelDispatchResult) throws -> Data {
        try encoder.encode(result)
    }

    public func decodeDispatchResult(from data: Data) throws -> KernelDispatchResult {
        try decoder.decode(KernelDispatchResult.self, from: data)
    }
}
