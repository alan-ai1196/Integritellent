import { nativeCall } from "./nativeBridge.ts";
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
  capabilities?: CapabilityDescriptor[];
};

type CapabilityGetEnvelopePayload = {
  ok: boolean;
  capability?: CapabilityDescriptor;
};

export async function invokeCapability<TResult>(
  capabilityId: string,
  input: Record<string, any> = {}
): Promise<TResult> {
  const response = await nativeCall<EnvelopeResponse<CapabilityInvokeEnvelopePayload<TResult>>>(
    "capability.invoke",
    {
      capability_id: capabilityId,
      input,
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
  const response = await nativeCall<EnvelopeResponse<CapabilityQueryEnvelopePayload<TResult>>>(
    "capability.query",
    {
      capability_id: capabilityId,
      input,
    }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(`capability.query failed for ${capabilityId}`);
  }
  return (payload.result ?? {}) as TResult;
}

export async function listCapabilities(): Promise<CapabilityDescriptor[]> {
  const response = await nativeCall<CapabilityListResponse>("registry.listCapabilities", {});
  if (!response?.ok || !Array.isArray(response.capabilities)) {
    throw new Error("registry.listCapabilities failed");
  }
  return response.capabilities;
}

export async function getCapability(capabilityId: string): Promise<CapabilityDescriptor> {
  const response = await nativeCall<EnvelopeResponse<CapabilityGetEnvelopePayload>>(
    "registry.getCapability",
    { capability_id: capabilityId }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok || !payload.capability) {
    throw new Error(`registry.getCapability failed for ${capabilityId}`);
  }
  return payload.capability;
}
