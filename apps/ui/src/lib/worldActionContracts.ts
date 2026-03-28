import { callWorldAction } from "./worldContracts.ts";

export async function createWorldPaneNode<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<TResult> {
  return callWorldAction<TResult>({
    type: "node.create",
    ...params,
  });
}

export async function updateWorldNode<TResult extends Record<string, any>>(
  nodeId: string,
  patch: Record<string, any>
): Promise<TResult> {
  return callWorldAction<TResult>({
    type: "node.update",
    node_id: nodeId,
    ...patch,
  });
}

export async function deleteWorldNode<TResult extends Record<string, any>>(
  nodeId: string
): Promise<TResult> {
  return callWorldAction<TResult>({
    type: "node.delete",
    node_id: nodeId,
  });
}

export async function createWorldReferenceEdge<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<TResult> {
  return callWorldAction<TResult>({
    type: "edge.create",
    ...params,
  });
}

export async function updateWorldEdge<TResult extends Record<string, any>>(
  edgeId: string,
  patch: Record<string, any>
): Promise<TResult> {
  return callWorldAction<TResult>({
    type: "edge.update",
    edge_id: edgeId,
    ...patch,
  });
}
