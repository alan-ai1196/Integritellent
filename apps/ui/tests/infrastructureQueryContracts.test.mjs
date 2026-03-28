import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  getRuntimeLiveState,
  getSystemBuildInfo,
  pingSystem,
} = await import("../src/lib/infrastructureQueryContracts.ts");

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

test("pingSystem unwraps infrastructure query envelope and adds tracing ids", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            version: "1.2.3",
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await pingSystem();

  assert.equal(invocations.length, 1);
  assert.equal(invocations[0].method, "system.ping");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, { ok: true, version: "1.2.3" });
});

test("getSystemBuildInfo unwraps infrastructure query envelope", async () => {
  setTestWindow({
    nativeBridge: {
      call: async () => ({
        message_type: "query",
        payload: {
          ok: true,
          version: "1.2.3",
          build_config: "Release",
        },
      }),
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await getSystemBuildInfo();

  assert.deepEqual(result, {
    ok: true,
    version: "1.2.3",
    build_config: "Release",
  });
});

test("getRuntimeLiveState keeps query params while routing through helper", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            state: {
              pane_id: "pane_1",
            },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await getRuntimeLiveState({ pane_id: "pane_1" });

  assert.equal(invocations[0].method, "runtime.getLiveState");
  assert.equal(invocations[0].params.pane_id, "pane_1");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, { ok: true, state: { pane_id: "pane_1" } });
});
