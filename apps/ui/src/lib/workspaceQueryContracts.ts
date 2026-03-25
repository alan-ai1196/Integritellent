import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type WorkspaceDomainQueryMethod =
  | "workspace.listSchemas"
  | "workspace.listViews"
  | "workspace.queryView"
  | "workspace.listChildren"
  | "workspace.getRunDetail"
  | "workspace.getBlock"
  | "workspace.getOpStatus"
  | "workspace.getIndexerStatus"
  | "workspace.getLogEventPayload";

export async function callWorkspaceDomainQuery<TPayload>(
  method: WorkspaceDomainQueryMethod,
  params: Record<string, any> = {}
): Promise<TPayload> {
  const response = await nativeCall<EnvelopeResponse<TPayload>>(method, params);
  return unwrapEnvelopePayload(response);
}

export async function listWorkspaceSchemas<TPayload>(): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.listSchemas", {});
}

export async function listWorkspaceViews<TPayload>(schemaId: string): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.listViews", { schema_id: schemaId });
}

export async function queryWorkspaceView<TPayload>(
  params: Record<string, any>
): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.queryView", params);
}

export async function listWorkspaceChildren<TPayload>(parentId: string): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.listChildren", { parent_id: parentId });
}

export async function getWorkspaceRunDetail<TPayload>(
  params: Record<string, any>
): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.getRunDetail", params);
}

export async function getWorkspaceBlock<TPayload>(blockId: string): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.getBlock", { block_id: blockId });
}

export async function getWorkspaceOpStatus<TPayload>(opId: string): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.getOpStatus", { op_id: opId });
}

export async function getWorkspaceIndexerStatus<TPayload>(): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.getIndexerStatus", {});
}

export async function getWorkspaceLogEventPayload<TPayload>(eventId: string): Promise<TPayload> {
  return callWorkspaceDomainQuery<TPayload>("workspace.getLogEventPayload", { event_id: eventId });
}
