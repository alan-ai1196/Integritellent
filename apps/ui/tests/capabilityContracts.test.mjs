import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const { invokeCapability } = await import("../src/lib/capabilityContracts.ts");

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

test("invokeCapability unwraps command envelope result", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            capability_id: "builtin.plugin.settings.update",
            result: {
              plugin_id: "com.integritellent.sample",
              values: { welcome_text: "updated" },
            },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await invokeCapability("builtin.plugin.settings.update", {
    plugin_id: "com.integritellent.sample",
    values: { welcome_text: "updated" },
  });

  assert.deepEqual(invocations, [
    {
      method: "capability.invoke",
      params: {
        capability_id: "builtin.plugin.settings.update",
        input: {
          plugin_id: "com.integritellent.sample",
          values: { welcome_text: "updated" },
        },
      },
    },
  ]);
  assert.deepEqual(result, {
    plugin_id: "com.integritellent.sample",
    values: { welcome_text: "updated" },
  });
});

test("invokeCapability throws on command envelope failure", async () => {
  setTestWindow({
    nativeBridge: {
      call: async () => ({
        message_type: "command",
        payload: {
          ok: false,
          capability_id: "builtin.plugin.settings.update",
          error: "plugin settings update failed",
        },
      }),
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await assert.rejects(
    () =>
      invokeCapability("builtin.plugin.settings.update", {
        plugin_id: "com.integritellent.sample",
        values: { welcome_text: "updated" },
      }),
    /plugin settings update failed/
  );
});
