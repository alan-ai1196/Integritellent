import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type InfrastructureCommandMethod =
  | "system.requestExit"
  | "diagnostics.collectBundle"
  | "diagnostics.setSafeModeOverride"
  | "shell.pickDirectory"
  | "shell.pickFile"
  | "shell.openPath"
  | "runtime.attachPane"
  | "runtime.setPaneBounds"
  | "runtime.detachPane"
  | "runtime.navigatePane"
  | "runtime.goBack"
  | "runtime.goForward"
  | "runtime.reloadPane"
  | "runtime.stopPane"
  | "runtime.restoreScroll"
  | "runtime.cacheNow"
  | "runtime.cancelCache";

export type InfrastructureCommandEnvelopePayload<TResult> = {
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

export async function callInfrastructureCommand<TResult extends Record<string, any>>(
  method: InfrastructureCommandMethod,
  params: Record<string, any> = {},
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  const correlationId = params.correlation_id ?? newMessageId("corr");
  const traceId = params.trace_id ?? newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<InfrastructureCommandEnvelopePayload<TResult>>>(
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

export async function requestSystemExit(): Promise<{ ok: boolean }> {
  return callInfrastructureCommand("system.requestExit", {});
}

export async function collectDiagnosticsBundle<TResult extends Record<string, any>>(
  params: Record<string, any> = {}
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("diagnostics.collectBundle", params);
}

export async function setDiagnosticsSafeModeOverride<TResult extends Record<string, any>>(
  enabled: boolean
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("diagnostics.setSafeModeOverride", { enabled });
}

export async function pickShellDirectory<TResult extends Record<string, any>>(
  params: Record<string, any> = {}
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("shell.pickDirectory", params);
}

export async function pickShellFile<TResult extends Record<string, any>>(
  params: Record<string, any> = {}
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("shell.pickFile", params);
}

export async function openShellPath(path: string): Promise<{ ok: boolean }> {
  return callInfrastructureCommand("shell.openPath", { path });
}

export async function startRuntimeCache<TResult extends Record<string, any>>(
  params: Record<string, any>,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.cacheNow", params, opts);
}

export async function cancelRuntimeCache<TResult extends Record<string, any>>(
  opId: string
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.cancelCache", { op_id: opId });
}
