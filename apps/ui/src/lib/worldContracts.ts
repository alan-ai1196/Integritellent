import { nativeCall } from "./nativeBridge.ts";

export type EnvelopeResponse<TPayload> = {
  envelope_version?: string;
  message_type?: "command" | "query" | "event" | string;
  name?: string;
  message_id?: string;
  correlation_id?: string | null;
  causation_id?: string | null;
  timestamp?: string;
  payload?: TPayload;
  meta?: Record<string, any>;
  context?: Record<string, any>;
  target?: Record<string, any>;
};

export type WorldActionEnvelopePayload<TResult> = {
  ok: boolean;
  action?: Record<string, any>;
  result?: TResult;
  error_code?: number;
  error?: string;
  agent_id?: string;
};

export function unwrapEnvelopePayload<TPayload>(
  response: EnvelopeResponse<TPayload> | TPayload
): TPayload {
  if (
    response &&
    typeof response === "object" &&
    "message_type" in (response as Record<string, unknown>) &&
    "payload" in (response as Record<string, unknown>)
  ) {
    const messageType = (response as EnvelopeResponse<TPayload>).message_type;
    if (messageType === "command" || messageType === "query" || messageType === "event") {
      return ((response as EnvelopeResponse<TPayload>).payload ?? {}) as TPayload;
    }
  }
  return response as TPayload;
}

export async function callWorldStateQuery<TPayload>(
  params: Record<string, any> = {}
): Promise<TPayload> {
  const response = await nativeCall<EnvelopeResponse<TPayload>>("world.state.query", params);
  return unwrapEnvelopePayload(response);
}

export async function callWorldAction<TResult>(
  action: Record<string, any>
): Promise<TResult> {
  const response = await nativeCall<EnvelopeResponse<WorldActionEnvelopePayload<TResult>>>(
    "world.action.apply",
    { action }
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(payload?.error || "world.action.apply failed");
  }
  return (payload.result ?? {}) as TResult;
}
