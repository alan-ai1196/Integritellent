import KernelBridge

public struct ShellOverviewSummary: Sendable, Hashable {
    public var workspaceTitle: String
    public var nodeCount: Int
    public var edgeCount: Int
    public var capabilityCount: Int
    public var builtInTemplateCount: Int
    public var userTemplateCount: Int
    public var activitySummary: KernelActivitySummary
    public var activityBreakdown: KernelActivityBreakdown

    public init(
        workspace: WorkspaceGraphSnapshot,
        capabilityCount: Int,
        templates: TemplateRegistryCatalog,
        events: [KernelEnvelope]
    ) {
        workspaceTitle = workspace.workspaceTitle
        nodeCount = workspace.nodes.count
        edgeCount = workspace.edges.count
        self.capabilityCount = capabilityCount
        builtInTemplateCount = templates.builtIn.count
        userTemplateCount = templates.user.count
        activitySummary = KernelActivitySummary(events: events)
        activityBreakdown = KernelActivityBreakdown(events: events)
    }
}
