type NativeResult<T> = T;

type NativeCallOptions = {
  timeoutMs?: number;
};

export type NativeAppExitCacheMessage = {
  type: "app-exit-cache";
  payload: {
    tab_id?: string;
    pane_id?: string;
  };
};

export type NativePopupOpenUrlMessage = {
  type: "popup-open-url";
  payload: {
    url?: string;
    opener_pane_id?: string;
    disposition?: string;
    user_gesture?: boolean;
  };
};

export type NativeLinkClickOpenUrlMessage = {
  type: "link-click-open-url";
  payload: {
    url?: string;
    opener_pane_id?: string;
    anchor_text?: string;
    source?: string;
  };
};

export type NativeExternalOpenUrlMessage = {
  type: "external-open-url";
  payload: {
    url?: string;
  };
};

export type NativeLiveStatePayload = {
  attached?: boolean;
  pane_id?: string | null;
  tab_id?: string | null;
  url?: string | null;
  title?: string | null;
  can_back?: boolean;
  can_forward?: boolean;
  loading?: boolean;
  attached_count?: number;
  attach_generation?: number;
};

export type NativeLiveStateChangedMessage = {
  type: "live-state-changed";
  payload: {
    pane_id?: string;
    removed?: boolean;
    state?: NativeLiveStatePayload;
  };
};

export type NativeUnknownUiMessage = {
  type: string;
  payload?: unknown;
};

export type NativeKnownUiMessage =
  | NativeAppExitCacheMessage
  | NativePopupOpenUrlMessage
  | NativeLinkClickOpenUrlMessage
  | NativeExternalOpenUrlMessage
  | NativeLiveStateChangedMessage;

export type NativeUiMessage = NativeKnownUiMessage | NativeUnknownUiMessage;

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

  const isLive =
    method === "runtime.attachPane" ||
    method === "runtime.setPaneBounds" ||
    method === "runtime.detachPane" ||
    method === "runtime.navigatePane" ||
    method === "runtime.goBack" ||
    method === "runtime.goForward" ||
    method === "runtime.reloadPane" ||
    method === "runtime.stopPane" ||
    method === "runtime.restoreScroll";
  const isLifecycle =
    method === "shell.panes.focus";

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
    return () => { };
  }
  return window.nativeBridge.subscribe(listener);
}
