type NativeResult<T> = T;

export async function nativeCall<T = unknown>(
  method: string,
  params?: unknown
): Promise<NativeResult<T>> {
  if (!window.nativeBridge?.call) {
    throw new Error("nativeBridge.call is not available (UI must be loaded from app://ui/)");
  }
  return window.nativeBridge.call(method, params) as Promise<T>;
}

