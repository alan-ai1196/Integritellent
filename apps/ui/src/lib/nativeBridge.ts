export type NativeCallOptions = {
  timeoutMs?: number;
};

const DEFAULT_NATIVE_CALL_TIMEOUT_MS = 10_000;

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

/**
 * Single transport seam between the UI and the host shell.
 *
 * Callers should not reach for this directly: the typed helpers in
 * `worldContracts.ts`, `domainCommandContracts.ts`, `domainQueryContracts.ts`,
 * `infrastructureCommandContracts.ts`, `infrastructureQueryContracts.ts`,
 * `workspaceQueryContracts.ts` and `capabilityContracts.ts` own the method names
 * and envelope unwrapping, which is what keeps the UI portable across shells.
 */
export async function nativeCall<T = unknown>(
  method: string,
  params: Record<string, unknown> = {},
  opts?: NativeCallOptions
): Promise<T> {
  const safeParams = params ?? {};
  const timeoutMs = opts?.timeoutMs ?? DEFAULT_NATIVE_CALL_TIMEOUT_MS;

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
