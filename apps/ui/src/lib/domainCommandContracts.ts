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
