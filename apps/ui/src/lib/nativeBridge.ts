type NativeResult<T> = T;

type NativeCallOptions = {
  timeoutMs?: number;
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
  params?: unknown,
  opts?: NativeCallOptions
): Promise<NativeResult<T>> {
  if (!window.nativeBridge?.call) {
    throw new Error("nativeBridge.call is not available (UI must be loaded from app://ui/)");
  }
  const timeoutMs = opts?.timeoutMs ?? 30_000;
  return withTimeout(window.nativeBridge.call(method, params) as Promise<T>, timeoutMs, method);
}
