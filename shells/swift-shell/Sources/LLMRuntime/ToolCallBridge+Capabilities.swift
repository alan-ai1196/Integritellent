import KernelBridge

public extension ToolCallBridge {
    static func capabilityPlaneBridge(
        bridge: any ShellKernelBridge,
        workspaceID: String,
        actorID: String = "swift-shell-llm"
    ) -> ToolCallBridge {
        ToolCallBridge(
            lookupCapabilities: { ids in
                try await bridge.lookupCapabilities(ids: ids)
            },
            invokeCapability: { capabilityID, arguments in
                let envelope = KernelEnvelope(
                    kind: .command,
                    messageName: "capability.invoke",
                    source: KernelEnvelopeSource(kind: "shell", id: "swift-shell.llm"),
                    actor: KernelEnvelopeActor(actorType: "local_user", actorID: actorID),
                    context: [
                        "workspace_id": .string(workspaceID),
                    ],
                    target: [
                        "capability_id": .string(capabilityID),
                    ],
                    payload: [
                        "arguments": .object(arguments),
                    ],
                    meta: [
                        "invoker": .string("llm-runtime"),
                    ]
                )
                return try await bridge.dispatch(command: envelope)
            }
        )
    }

    static func toolDefinitions(from capabilities: [CapabilityDescriptor]) -> [LLMToolDefinition] {
        capabilities.map {
            LLMToolDefinition(
                id: $0.id,
                name: $0.name,
                summary: $0.summary
            )
        }
    }
}

public extension LLMRequest {
    func appendingCapabilityTools(_ capabilities: [CapabilityDescriptor]) -> LLMRequest {
        var updated = self
        updated.tools.append(contentsOf: ToolCallBridge.toolDefinitions(from: capabilities))
        return updated
    }
}
