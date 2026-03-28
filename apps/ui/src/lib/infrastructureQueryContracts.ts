import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type InfrastructureQueryMethod =
  | "system.ping"
  | "system.getBuildInfo"
  | "runtime.getLiveState"
  | "diagnostics.tailLogs"
  | "diagnostics.getSnapshot"
  | "diagnostics.listInteractables";

function newMessageId(prefix: string) {
  const cryptoObject = (globalThis as any).crypto;
  if (cryptoObject?.randomUUID) {
    return `${prefix}_${cryptoObject.randomUUID()}`;
  }
  return `${prefix}_${Date.now()}_${Math.random().toString(16).slice(2)}`;
}

export async function callInfrastructureQuery<TPayload>(
  method: InfrastructureQueryMethod,
  params: Record<string, any> = {},
  opts?: { timeoutMs?: number }
): Promise<TPayload> {
  const correlationId = params.correlation_id ?? newMessageId("corr");
  const traceId = params.trace_id ?? newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<TPayload>>(
    method,
    {
      ...params,
      correlation_id: correlationId,
      trace_id: traceId,
    },
    opts
  );
  return unwrapEnvelopePayload(response);
}

export async function pingSystem<TPayload>(): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("system.ping", {});
}

export async function getSystemBuildInfo<TPayload>(): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("system.getBuildInfo", {});
}

export async function getRuntimeLiveState<TPayload>(
  params: Record<string, any> = {}
): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("runtime.getLiveState", params);
}

export async function getDiagnosticsTailLogs<TPayload>(
  params: Record<string, any> = {}
): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("diagnostics.tailLogs", params);
}

export async function getDiagnosticsSnapshot<TPayload>(
  params: Record<string, any> = {}
): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("diagnostics.getSnapshot", params);
}

export async function listDiagnosticsInteractables<TPayload>(
  params: Record<string, any> = {}
): Promise<TPayload> {
  return callInfrastructureQuery<TPayload>("diagnostics.listInteractables", params);
}
