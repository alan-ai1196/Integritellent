import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type DomainQueryMethod =
  | "env.list"
  | "share.templates.list"
  | "snapshot.pane.list";

export async function callDomainQuery<TPayload>(
  method: DomainQueryMethod,
  params: Record<string, any> = {}
): Promise<TPayload> {
  const response = await nativeCall<EnvelopeResponse<TPayload>>(method, params);
  return unwrapEnvelopePayload(response);
}

export async function listEnvironments<TPayload>(): Promise<TPayload> {
  return callDomainQuery<TPayload>("env.list", {});
}

export async function listTemplates<TPayload>(): Promise<TPayload> {
  return callDomainQuery<TPayload>("share.templates.list", {});
}

export async function listPaneSnapshots<TPayload>(paneId: string): Promise<TPayload> {
  return callDomainQuery<TPayload>("snapshot.pane.list", { pane_id: paneId });
}
