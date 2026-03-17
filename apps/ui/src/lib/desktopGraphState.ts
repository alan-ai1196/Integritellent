import React from "react";
import { nativeCall } from "./nativeBridge";

export type DesktopNodeLike = {
    node_id: string;
    workspace_id: string;
    node_type: string;
    state: string;
    source_tab_id?: string | null;
    quick_resume_enabled?: boolean;
    z_index: number;
};

export type DesktopEdgeLike = {
    edge_id: string;
    workspace_id: string;
    created_at_ms: number;
};

export type WorkbenchPaneLike = {
    pane_id: string;
    tab_id: string;
};

export type VNextStateResponseLike<TNode extends DesktopNodeLike, TEdge extends DesktopEdgeLike> = {
    ok: boolean;
    workspace_id?: string;
    nodes?: TNode[];
    edges?: TEdge[];
};

type QueryEnvelopeResponseLike<TPayload> = {
    message_type?: string;
    payload?: TPayload;
};

function unwrapQueryPayload<TPayload>(response: QueryEnvelopeResponseLike<TPayload> | TPayload): TPayload {
    if (
        response &&
        typeof response === "object" &&
        "message_type" in (response as Record<string, unknown>) &&
        (response as QueryEnvelopeResponseLike<TPayload>).message_type === "query" &&
        "payload" in (response as Record<string, unknown>)
    ) {
        return ((response as QueryEnvelopeResponseLike<TPayload>).payload ?? {}) as TPayload;
    }
    return response as TPayload;
}

function buildPaneAutoLiveDisabled<TNode extends DesktopNodeLike>(nodes: TNode[]) {
    const disabled: Record<string, boolean> = {};
    for (const node of nodes) {
        if (node.node_type !== "pane") continue;
        if (node.state === "closed" || node.quick_resume_enabled) {
            disabled[node.node_id] = true;
            if (node.source_tab_id) {
                disabled[node.source_tab_id] = true;
            }
        }
    }
    return disabled;
}

export function useDesktopGraphState<
    TNode extends DesktopNodeLike,
    TEdge extends DesktopEdgeLike,
    TPane extends WorkbenchPaneLike
>() {
    const [desktopNodes, setDesktopNodes] = React.useState<TNode[]>([]);
    const [desktopEdges, setDesktopEdges] = React.useState<TEdge[]>([]);
    const [paneAutoLiveDisabled, setPaneAutoLiveDisabled] = React.useState<Record<string, boolean>>({});

    const mergeDesktopNode = React.useCallback((row: TNode) => {
        setDesktopNodes((prev) => {
            const byId = new Map(prev.map((node) => [node.node_id, node]));
            byId.set(row.node_id, row);
            return Array.from(byId.values()).sort((a, b) => a.z_index - b.z_index);
        });
    }, []);

    const mergeDesktopEdge = React.useCallback((row: TEdge) => {
        setDesktopEdges((prev) => {
            const byId = new Map(prev.map((edge) => [edge.edge_id, edge]));
            byId.set(row.edge_id, row);
            return Array.from(byId.values()).sort((a, b) => a.created_at_ms - b.created_at_ms);
        });
    }, []);

    const findDesktopNodeForPane = React.useCallback((pane: TPane): TNode | null => {
        for (const node of desktopNodes) {
            if (node.node_type !== "pane") continue;
            if (node.node_id === pane.pane_id) return node;
            if (node.source_tab_id && node.source_tab_id === pane.tab_id) return node;
        }
        return null;
    }, [desktopNodes]);

    const loadDesktopGraphState = React.useCallback(async (workspaceId: string) => {
        if (!workspaceId) {
            setDesktopNodes([]);
            setDesktopEdges([]);
            setPaneAutoLiveDisabled({});
            return { nodes: [], edges: [] };
        }
        try {
            const resp = await nativeCall<QueryEnvelopeResponseLike<VNextStateResponseLike<TNode, TEdge>>>("world.state.query", {
                workspace_id: workspaceId,
            });
            const state = unwrapQueryPayload<VNextStateResponseLike<TNode, TEdge>>(resp);
            if (!state.ok) {
                setDesktopNodes([]);
                setDesktopEdges([]);
                setPaneAutoLiveDisabled({});
                return { nodes: [], edges: [] };
            }
            const nodes = (state.nodes ?? []).filter((node) => node.workspace_id === workspaceId);
            const edges = (state.edges ?? []).filter((edge) => edge.workspace_id === workspaceId);
            setDesktopNodes(nodes);
            setDesktopEdges(edges);
            setPaneAutoLiveDisabled(buildPaneAutoLiveDisabled(nodes));
            return { nodes, edges };
        } catch {
            setDesktopNodes([]);
            setDesktopEdges([]);
            setPaneAutoLiveDisabled({});
            return { nodes: [], edges: [] };
        }
    }, []);

    return {
        desktopNodes,
        setDesktopNodes,
        desktopEdges,
        setDesktopEdges,
        paneAutoLiveDisabled,
        setPaneAutoLiveDisabled,
        mergeDesktopNode,
        mergeDesktopEdge,
        findDesktopNodeForPane,
        loadDesktopGraphState,
    };
}
