import { test, afterEach } from "node:test";
import assert from "node:assert/strict";

const { nativeCall, subscribeNativeMessages } = await import("../src/lib/nativeBridge.ts");

function setTestWindow(windowValue) {
  Object.defineProperty(globalThis, "window", {
    configurable: true,
    writable: true,
    value: windowValue,
  });
}

afterEach(() => {
  delete globalThis.window;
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
  const seen = [];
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
  const invocations = [];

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

  const result = await nativeCall("system.ping", { value: 42 });

  assert.deepEqual(invocations, [{ method: "system.ping", params: { value: 42 } }]);
  assert.deepEqual(result, { ok: true, echoed: { value: 42 } });
});
