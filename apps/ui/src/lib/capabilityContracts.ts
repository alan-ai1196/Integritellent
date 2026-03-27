import { nativeCall } from "./nativeBridge.ts";
import type { DiscoveryReport, DiscoveryResult } from "./discoveryContracts.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type CapabilityDescriptor = Record<string, any>;

export type CapabilityInvokeEnvelopePayload<TResult> = {
  ok: boolean;
  capability_id: string;
  input?: Record<string, any>;
  result?: TResult;
  error_code?: number;
  error?: string;
};

export type CapabilityQueryEnvelopePayload<TResult> = {
  ok: boolean;
  capability_id: string;
  input?: Record<string, any>;
  result?: TResult;
};

type CapabilityListResponse = {
  ok: boolean;
  items?: CapabilityDescriptor[];
  report?: DiscoveryReport;
};

type CapabilityGetEnvelopePayload = {
  ok: boolean;
  capability?: CapabilityDescriptor;
};

function newMessageId(prefix: string) {
  const cryptoObject = (globalThis as any).crypto;
  if (cryptoObject?.randomUUID) {
    return `${prefix}_${cryptoObject.randomUUID()}`;
  }
  return `${prefix}_${Date.now()}_${Math.random().toString(16).slice(2)}`;
}

export async function invokeCapability<TResult>(
  capabilityId: string,
  input: Record<string, any> = {}
): Promise<TResult> {
  const correlationId = newMessageId("corr");
  const traceId = newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<CapabilityInvokeEnvelopePayload<TResult>>>(
    "capability.invoke",
    {
      capability_id: capabilityId,
      input,
      correlation_id: correlationId,
      trace_id: traceId,
    }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(payload?.error || `capability.invoke failed for ${capabilityId}`);
  }
  return (payload.result ?? {}) as TResult;
}

export async function queryCapability<TResult>(
  capabilityId: string,
  input: Record<string, any> = {}
): Promise<TResult> {
  const correlationId = newMessageId("corr");
  const traceId = newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<CapabilityQueryEnvelopePayload<TResult>>>(
    "capability.query",
    {
      capability_id: capabilityId,
      input,
      correlation_id: correlationId,
      trace_id: traceId,
    }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(`capability.query failed for ${capabilityId}`);
  }
  return (payload.result ?? {}) as TResult;
}

export async function listCapabilities(): Promise<DiscoveryResult<CapabilityDescriptor>> {
  const correlationId = newMessageId("corr");
  const traceId = newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<CapabilityListResponse>>(
    "registry.listCapabilities",
    {
      correlation_id: correlationId,
      trace_id: traceId,
    }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok || !Array.isArray(payload.items) || !payload.report) {
    throw new Error("registry.listCapabilities failed");
  }
  return {
    items: payload.items,
    report: payload.report,
  };
}

export async function getCapability(capabilityId: string): Promise<CapabilityDescriptor> {
  const correlationId = newMessageId("corr");
  const traceId = newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<CapabilityGetEnvelopePayload>>(
    "registry.getCapability",
    {
      capability_id: capabilityId,
      correlation_id: correlationId,
      trace_id: traceId,
    }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok || !payload.capability) {
    throw new Error(`registry.getCapability failed for ${capabilityId}`);
  }
  return payload.capability;
}
