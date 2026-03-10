const nodeTest: typeof import("node:test") = await import("node:test");
const assert: typeof import("node:assert/strict") = await import("node:assert/strict");

import { nativeCall, subscribeNativeMessages, type NativeUiMessage } from "../src/lib/nativeBridge.ts";

const { test } = nodeTest;

type TestWindow = {
  nativeBridge?: {
    call?: (method: string, params?: unknown) => Promise<any>;
    subscribe?: (listener: (message: NativeUiMessage) => void) => () => void;
  };
  setTimeout: typeof globalThis.setTimeout;
  clearTimeout: typeof globalThis.clearTimeout;
};

function setTestWindow(windowValue: TestWindow) {
  Object.defineProperty(globalThis, "window", {
    configurable: true,
    writable: true,
    value: windowValue,
  });
}

nodeTest.afterEach(() => {
  delete (globalThis as any).window;
});

test("subscribeNativeMessages falls back to noop when bridge is unavailable", () => {
  setTestWindow({
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const unsubscribe = subscribeNativeMessages(() => {
    throw new Error("listener should not run");
  });

  assert.equal(typeof unsubscribe, "function");
  unsubscribe();
});

test("subscribeNativeMessages delegates to native bridge subscribe", () => {
  const seen: NativeUiMessage[] = [];
  let unsubscribed = false;

  setTestWindow({
    nativeBridge: {
      subscribe: (listener) => {
        listener({ type: "popup-open-url", payload: { url: "https://example.com" } });
        return () => {
          unsubscribed = true;
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const unsubscribe = subscribeNativeMessages((message) => {
    seen.push(message);
  });

  assert.deepEqual(seen, [
    { type: "popup-open-url", payload: { url: "https://example.com" } },
  ]);

  unsubscribe();
  assert.equal(unsubscribed, true);
});

test("nativeCall forwards method and params to nativeBridge.call", async () => {
  const invocations: Array<{ method: string; params: unknown }> = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return { ok: true, echoed: params };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await nativeCall<{ ok: boolean; echoed: unknown }>("ping", { value: 42 });

  assert.deepEqual(invocations, [{ method: "ping", params: { value: 42 } }]);
  assert.deepEqual(result, { ok: true, echoed: { value: 42 } });
});
