import { nativeCall } from "./nativeBridge.ts";
import { unwrapEnvelopePayload, type EnvelopeResponse } from "./worldContracts.ts";

export type CapabilityInvokeEnvelopePayload<TResult> = {
  ok: boolean;
  capability_id: string;
  input?: Record<string, any>;
  result?: TResult;
  error_code?: number;
  error?: string;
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
