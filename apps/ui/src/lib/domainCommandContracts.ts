import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type DomainCommandMethod =
  | "env.create"
  | "env.setDefault"
  | "env.delete"
  | "env.bindPane"
  | "workspace.create"
  | "workspace.update"
  | "workspace.copy"
  | "workspace.delete"
  | "workspace.setDefault"
  | "workspace.switch"
  | "shell.tabs.setActive"
  | "shell.tabs.reorder"
  | "shell.panes.focus"
  | "node.create"
  | "node.move"
  | "node.delete"
  | "node.setContent"
  | "node.setMeta"
  | "snapshot.workspace.freeze"
  | "snapshot.workspace.restore"
  | "snapshot.workspace.pin"
  | "snapshot.workspace.delete"
  | "snapshot.pane.create"
  | "snapshot.pane.restore"
  | "audit.reindex"
  | "share.exportTemplateSafe"
  | "share.importTemplateSafe";

export type DomainCommandEnvelopePayload<TResult> = {
  ok: boolean;
  error_code?: number;
  error?: string;
} & TResult;

function newMessageId(prefix: string) {
  const cryptoObject = (globalThis as any).crypto;
  if (cryptoObject?.randomUUID) {
    return `${prefix}_${cryptoObject.randomUUID()}`;
  }
  return `${prefix}_${Date.now()}_${Math.random().toString(16).slice(2)}`;
}

export async function callDomainCommand<TResult extends Record<string, any>>(
  method: DomainCommandMethod,
  params: Record<string, any> = {},
  opts?: { timeoutMs?: number }
): Promise<DomainCommandEnvelopePayload<TResult>> {
  const correlationId = params.correlation_id ?? newMessageId("corr");
  const traceId = params.trace_id ?? newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<DomainCommandEnvelopePayload<TResult>>>(
    method,
    {
      ...params,
      correlation_id: correlationId,
      trace_id: traceId,
    },
    opts
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(payload?.error || `${method} failed`);
  }
  return payload;
}

export async function createEnvironmentCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("env.create", params);
}

export async function setDefaultEnvironmentCommand<TResult extends Record<string, any>>(
  envId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("env.setDefault", { env_id: envId });
}

export async function deleteEnvironmentCommand<TResult extends Record<string, any>>(
  envId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("env.delete", { env_id: envId });
}

export async function bindPaneEnvironmentCommand<TResult extends Record<string, any>>(
  paneId: string,
  envId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("env.bindPane", { pane_id: paneId, env_id: envId });
}

export async function createWorkspaceCommand<TResult extends Record<string, any>>(
  params: Record<string, any>,
  opts?: { timeoutMs?: number }
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.create", params, opts);
}

export async function updateWorkspaceCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.update", params);
}

export async function copyWorkspaceCommand<TResult extends Record<string, any>>(
  workspaceId: string,
  name?: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.copy", {
    workspace_id: workspaceId,
    ...(name !== undefined ? { name } : {}),
  });
}

export async function deleteWorkspaceCommand<TResult extends Record<string, any>>(
  workspaceId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.delete", { workspace_id: workspaceId });
}

export async function setDefaultWorkspaceCommand<TResult extends Record<string, any>>(
  workspaceId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.setDefault", { workspace_id: workspaceId });
}

export async function switchWorkspaceCommand<TResult extends Record<string, any>>(
  workspaceId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("workspace.switch", { workspace_id: workspaceId });
}

export async function setActiveShellTabCommand<TResult extends Record<string, any>>(
  workspaceId: string,
  tabId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("shell.tabs.setActive", {
    workspace_id: workspaceId,
    tab_id: tabId,
  });
}

export async function reorderShellTabsCommand<TResult extends Record<string, any>>(
  workspaceId: string,
  tabIds: string[]
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("shell.tabs.reorder", {
    workspace_id: workspaceId,
    tab_ids: tabIds,
  });
}

export async function focusShellPaneCommand<TResult extends Record<string, any>>(
  workspaceId: string,
  paneId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("shell.panes.focus", {
    workspace_id: workspaceId,
    pane_id: paneId,
  });
}

export async function freezeWorkspaceSnapshotCommand<TResult extends Record<string, any>>(
  params: Record<string, any> = {}
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.workspace.freeze", params);
}

export async function restoreWorkspaceSnapshotCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.workspace.restore", params);
}

export async function pinWorkspaceSnapshotCommand<TResult extends Record<string, any>>(
  snapshotId: string,
  pinned: boolean
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.workspace.pin", { snapshot_id: snapshotId, pinned });
}

export async function deleteWorkspaceSnapshotCommand<TResult extends Record<string, any>>(
  snapshotId: string
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.workspace.delete", { snapshot_id: snapshotId });
}

export async function createPaneSnapshotCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.pane.create", params);
}

export async function createNodeCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("node.create", params);
}

export async function moveNodeCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("node.move", params);
}

export async function deleteNodeCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("node.delete", params);
}

export async function setNodeContentCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("node.setContent", params);
}

export async function setNodeMetaCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("node.setMeta", params);
}

export async function restorePaneSnapshotCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("snapshot.pane.restore", params);
}

export async function reindexAuditCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("audit.reindex", params);
}

export async function exportShareTemplateCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("share.exportTemplateSafe", params);
}

export async function importShareTemplateCommand<TResult extends Record<string, any>>(
  params: Record<string, any>
): Promise<DomainCommandEnvelopePayload<TResult>> {
  return callDomainCommand<TResult>("share.importTemplateSafe", params);
}
