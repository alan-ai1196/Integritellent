import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  getCapability,
  invokeCapability,
  listCapabilities,
  queryCapability,
} = await import("../src/lib/capabilityContracts.ts");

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
        correlation_id: invocations[0].params.correlation_id,
        trace_id: invocations[0].params.trace_id,
      },
    },
  ]);
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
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

test("queryCapability unwraps query envelope result", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            capability_id: "builtin.event.stream.query",
            result: {
              next_cursor: 42,
              events: [],
            },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await queryCapability("builtin.event.stream.query", {
    cursor: 12,
    limit: 50,
    include_world_events: false,
    include_agent_events: true,
  });

  assert.deepEqual(invocations, [
    {
      method: "capability.query",
      params: {
        capability_id: "builtin.event.stream.query",
        input: {
          cursor: 12,
          limit: 50,
          include_world_events: false,
          include_agent_events: true,
        },
        correlation_id: invocations[0].params.correlation_id,
        trace_id: invocations[0].params.trace_id,
      },
    },
  ]);
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, {
    next_cursor: 42,
    events: [],
  });
});

test("listCapabilities returns registry descriptors", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            capabilities: [
              { capability_id: "builtin.agent.state.query" },
              { capability_id: "builtin.event.stream.query" },
            ],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await listCapabilities();

  assert.deepEqual(invocations, [
    {
      method: "registry.listCapabilities",
      params: {
        correlation_id: invocations[0].params.correlation_id,
        trace_id: invocations[0].params.trace_id,
      },
    },
  ]);
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, [
    { capability_id: "builtin.agent.state.query" },
    { capability_id: "builtin.event.stream.query" },
  ]);
});

test("getCapability unwraps descriptor envelope", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            capability: {
              capability_id: "builtin.agent.audit.configure",
              provider_id: "integritellent.core",
            },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await getCapability("builtin.agent.audit.configure");

  assert.deepEqual(invocations, [
    {
      method: "registry.getCapability",
      params: {
        capability_id: "builtin.agent.audit.configure",
        correlation_id: invocations[0].params.correlation_id,
        trace_id: invocations[0].params.trace_id,
      },
    },
  ]);
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, {
    capability_id: "builtin.agent.audit.configure",
    provider_id: "integritellent.core",
  });
});
