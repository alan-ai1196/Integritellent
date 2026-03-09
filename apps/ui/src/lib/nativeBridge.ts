type NativeResult<T> = T;

type NativeCallOptions = {
  timeoutMs?: number;
};

export type NativeUiMessage<T = unknown> = {
  type: string;
  payload?: T;
};

function withTimeout<T>(promise: Promise<T>, timeoutMs: number, label: string): Promise<T> {
  return new Promise((resolve, reject) => {
    const timer = window.setTimeout(() => {
      reject(new Error(`${label} timed out after ${timeoutMs}ms`));
    }, timeoutMs);
    promise
      .then((value) => {
        window.clearTimeout(timer);
        resolve(value);
      })
      .catch((err) => {
        window.clearTimeout(timer);
        reject(err);
      });
  });
}

export async function nativeCall<T = unknown>(
  method: string,
  params: any = {},
  opts?: { timeoutMs?: number }
): Promise<T> {
  const safeParams = params ?? {};
  const timeoutMs = opts?.timeoutMs ?? 10_000;

  // -------- DEBUG + GUARD BEGIN --------
  const w = window as any;

  const trace = !!w.__LIVE_TRACE;
  const tracePane: string | undefined = w.__LIVE_TRACE_PANE;
  const blockPanes: Set<string> | undefined = w.__LIVE_BLOCK_PANES;

  const paneId: string | undefined = safeParams?.pane_id;

  const isLive = typeof method === "string" && method.startsWith("live.");
  const isLifecycle =
    method === "desktop.deletePane" ||
    method === "desktop.deleteTab" ||
    method === "desktop.focusPane";

  if (isLive && paneId && blockPanes?.has(paneId)) {
    if (trace && (!tracePane || tracePane === paneId)) {
      console.debug("[IPC][BLOCK]", method, safeParams, "\nSTACK:\n", new Error().stack);
    }
    return ({ ok: false, blocked: true } as unknown) as T;
  }

  if (trace && (isLive || isLifecycle)) {
    if (!tracePane || !paneId || tracePane === paneId) {
      console.debug("[IPC]", method, safeParams, "\nSTACK:\n", new Error().stack);
    }
  }
  // -------- DEBUG + GUARD END --------

  if (!window.nativeBridge?.call) {
    throw new Error(
      "nativeBridge.call is not available (UI must be loaded from app://ui/)"
    );
  }

  return withTimeout(
    window.nativeBridge.call(method, safeParams) as Promise<T>,
    timeoutMs,
    method
  );
}

export function subscribeNativeMessages(
  listener: (message: NativeUiMessage) => void
): () => void {
  if (!window.nativeBridge?.subscribe) {
    return () => {};
  }
  return window.nativeBridge.subscribe(listener);
}
