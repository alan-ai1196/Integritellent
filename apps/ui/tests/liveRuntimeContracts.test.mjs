import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  attachRuntimePane,
  goBackRuntimePane,
  navigateRuntimePane,
} = await import("../src/lib/liveRuntimeContracts.ts");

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

test("attachRuntimePane routes through infrastructure command helper", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: { ok: true, state: { pane_id: "pane_1" } },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await attachRuntimePane({ pane_id: "pane_1", tab_id: "tab_1" });

  assert.equal(invocations[0].method, "runtime.attachPane");
  assert.equal(invocations[0].params.pane_id, "pane_1");
  assert.equal(invocations[0].params.tab_id, "tab_1");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, { ok: true, state: { pane_id: "pane_1" } });
});

test("navigateRuntimePane forwards pane id and url", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: { ok: true },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await navigateRuntimePane("pane_1", "https://example.com");

  assert.equal(invocations[0].method, "runtime.navigatePane");
  assert.equal(invocations[0].params.pane_id, "pane_1");
  assert.equal(invocations[0].params.url, "https://example.com");
  assert.deepEqual(result, { ok: true });
});

test("goBackRuntimePane keeps runtime pane action scoped to pane id", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: { ok: true },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await goBackRuntimePane("pane_9");

  assert.equal(invocations[0].method, "runtime.goBack");
  assert.equal(invocations[0].params.pane_id, "pane_9");
});
