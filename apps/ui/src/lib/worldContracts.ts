import { nativeCall, type NativeCallOptions } from "./nativeBridge.ts";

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

function newMessageId(prefix: string) {
  const cryptoObject = (globalThis as any).crypto;
  if (cryptoObject?.randomUUID) {
    return `${prefix}_${cryptoObject.randomUUID()}`;
  }
  return `${prefix}_${Date.now()}_${Math.random().toString(16).slice(2)}`;
}

export async function callWorldStateQuery<TPayload>(
  params: Record<string, any> = {},
  opts?: NativeCallOptions
): Promise<TPayload> {
  const correlationId = params.correlation_id ?? newMessageId("corr");
  const traceId = params.trace_id ?? newMessageId("trace");
  const response = await nativeCall<EnvelopeResponse<TPayload>>(
    "world.state.query",
    {
      ...params,
      correlation_id: correlationId,
      trace_id: traceId,
    },
    opts
  );
  return unwrapEnvelopePayload(response);
}

export async function callWorldAction<TResult>(
  action: Record<string, any>,
  opts?: NativeCallOptions
): Promise<TResult> {
  const {
    correlation_id: requestedCorrelationId,
    causation_id: requestedCausationId,
    trace_id: requestedTraceId,
    ...actionPayload
  } = action;
  const correlationId = requestedCorrelationId ?? newMessageId("corr");
  const traceId = requestedTraceId ?? newMessageId("trace");
  const requestParams: Record<string, any> = {
    action: {
      ...actionPayload,
      correlation_id: correlationId,
    },
    correlation_id: correlationId,
    trace_id: traceId,
  };
  if (requestedCausationId !== undefined) {
    requestParams.causation_id = requestedCausationId;
  }
  const response = await nativeCall<EnvelopeResponse<WorldActionEnvelopePayload<TResult>>>(
    "world.action.apply",
    requestParams,
    opts
  );
  const payload = unwrapEnvelopePayload(response);
  if (!payload?.ok) {
    throw new Error(payload?.error || "world.action.apply failed");
  }
  return (payload.result ?? {}) as TResult;
}
