import {
  callInfrastructureCommand,
  type InfrastructureCommandEnvelopePayload,
} from "./infrastructureCommandContracts.ts";

export async function attachRuntimePane<TResult extends Record<string, any>>(
  params: Record<string, any>,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.attachPane", params, opts);
}

export async function setRuntimePaneBounds<TResult extends Record<string, any>>(
  params: Record<string, any>,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.setPaneBounds", params, opts);
}

export async function detachRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.detachPane", { pane_id: paneId }, opts);
}

export async function navigateRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  url: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.navigatePane", { pane_id: paneId, url }, opts);
}

export async function goBackRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.goBack", { pane_id: paneId }, opts);
}

export async function goForwardRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.goForward", { pane_id: paneId }, opts);
}

export async function reloadRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.reloadPane", { pane_id: paneId }, opts);
}

export async function stopRuntimePane<TResult extends Record<string, any>>(
  paneId: string,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.stopPane", { pane_id: paneId }, opts);
}

export async function restoreRuntimeScroll<TResult extends Record<string, any>>(
  params: Record<string, any>,
  opts?: { timeoutMs?: number }
): Promise<InfrastructureCommandEnvelopePayload<TResult>> {
  return callInfrastructureCommand<TResult>("runtime.restoreScroll", params, opts);
}
