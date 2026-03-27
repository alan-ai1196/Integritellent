import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  callInfrastructureCommand,
  requestSystemExit,
} = await import("../src/lib/infrastructureCommandContracts.ts");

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

test("requestSystemExit sends infrastructure command through envelope helper", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await requestSystemExit();

  assert.equal(invocations.length, 1);
  assert.equal(invocations[0].method, "system.requestExit");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, { ok: true });
});

test("callInfrastructureCommand throws on command envelope failure payload", async () => {
  setTestWindow({
    nativeBridge: {
      call: async () => ({
        message_type: "command",
        payload: {
          ok: false,
          error: "runtime.cacheNow failed",
        },
      }),
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await assert.rejects(
    () => callInfrastructureCommand("runtime.cacheNow", { workspace_id: "ws_1" }),
    /runtime\.cacheNow failed/
  );
});
