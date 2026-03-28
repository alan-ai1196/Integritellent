import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  invokePluginContextActionCapability,
  invokePluginCommandCapability,
  queryPluginRegistry,
  updatePluginSettingsCapability,
} = await import("../src/lib/pluginCapabilityContracts.ts");
const {
  resolvePluginAction,
} = await import("../src/lib/pluginActionResolution.ts");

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

test("queryPluginRegistry routes through builtin plugin registry capability", async () => {
  const invocations = [];
  const report = {
    subject_kind: "plugin",
    total_count: 0,
    returned_count: 0,
    visible_count: 0,
    hidden_count: 0,
    policy_filtered_count: 0,
    compatibility_filtered_count: 0,
    provider_filtered_count: 0,
    scope_filtered_count: 0,
    env_filtered_count: 0,
    search_filtered_count: 0,
    deprecated_count: 0,
    disabled_count: 0,
    warnings: [],
    summary_tags: [],
    subject_specific: {},
  };
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            capability_id: "builtin.plugin.registry.query",
            result: {
              items: [],
              report,
            },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await queryPluginRegistry();

  assert.equal(invocations[0].method, "capability.query");
  assert.equal(invocations[0].params.capability_id, "builtin.plugin.registry.query");
  assert.deepEqual(result, {
    items: [],
    report,
  });
});

test("updatePluginSettingsCapability routes through builtin plugin settings capability", async () => {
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
            result: { values: { enabled: true } },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await updatePluginSettingsCapability("plugin.a", { enabled: true });

  assert.equal(invocations[0].params.capability_id, "builtin.plugin.settings.update");
  assert.equal(invocations[0].params.input.plugin_id, "plugin.a");
  assert.deepEqual(result, { values: { enabled: true } });
});

test("invokePluginCommandCapability routes through builtin plugin command capability", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            capability_id: "builtin.plugin.command.invoke",
            result: { action: "open_plugin_pane" },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await invokePluginCommandCapability("plugin.a", "cmd.open", "pane_1", "tab_1");

  assert.equal(invocations[0].params.capability_id, "builtin.plugin.command.invoke");
  assert.equal(invocations[0].params.input.command_id, "cmd.open");
  assert.deepEqual(result, { action: "open_plugin_pane" });
});

test("invokePluginContextActionCapability routes through builtin plugin context action capability", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            capability_id: "builtin.plugin.context_action.invoke",
            result: { action: "open_plugin_pane" },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await invokePluginContextActionCapability("plugin.a", "action.open", "pane_1", "tab_1");

  assert.equal(invocations[0].params.capability_id, "builtin.plugin.context_action.invoke");
  assert.equal(invocations[0].params.input.action_id, "action.open");
  assert.deepEqual(result, { action: "open_plugin_pane" });
});

test("resolvePluginAction routes command refs through plugin command capability", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            capability_id: "builtin.plugin.command.invoke",
            result: { action: "open_plugin_pane", target_url: "plugin://plugin.a/home" },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await resolvePluginAction(
    "plugin.a",
    { command_ref: "cmd.open" },
    { pane_id: "pane_1", tab_id: "tab_1" }
  );

  assert.equal(invocations[0].params.capability_id, "builtin.plugin.command.invoke");
  assert.equal(invocations[0].params.input.command_id, "cmd.open");
  assert.deepEqual(result, { action: "open_plugin_pane", target_url: "plugin://plugin.a/home" });
});
