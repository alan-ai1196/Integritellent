export async function nativeCall(method, params) {
    if (!window.nativeBridge?.call) {
        throw new Error("nativeBridge.call is not available (UI must be loaded from app://ui/)");
    }
    return window.nativeBridge.call(method, params);
}
