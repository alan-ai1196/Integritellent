import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  createWorldPaneNode,
  createWorldReferenceEdge,
  updateWorldNode,
} = await import("../src/lib/worldActionContracts.ts");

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

test("createWorldPaneNode forwards pane creation through world action helper", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            result: { node: { node_id: "node_1" } },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await createWorldPaneNode({
    workspace_id: "ws_1",
    node_type: "pane",
  });

  assert.equal(invocations[0].method, "world.action.apply");
  const { correlation_id: correlationId, ...action } = invocations[0].params.action;
  assert.deepEqual(action, {
    type: "node.create",
    workspace_id: "ws_1",
    node_type: "pane",
  });
  assert.match(correlationId, /^corr_/);
  assert.equal(invocations[0].params.correlation_id, correlationId);
  assert.match(invocations[0].params.trace_id, /^trace_/);
  assert.deepEqual(result, { node: { node_id: "node_1" } });
});

test("updateWorldNode forwards node id and patch through world action helper", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            result: { node: { node_id: "node_2" } },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await updateWorldNode("node_2", { quick_resume_enabled: true });

  assert.equal(invocations[0].params.action.type, "node.update");
  assert.equal(invocations[0].params.action.node_id, "node_2");
  assert.equal(invocations[0].params.action.quick_resume_enabled, true);
});

test("createWorldReferenceEdge forwards edge creation through world action helper", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            result: { edge: { edge_id: "edge_1" } },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await createWorldReferenceEdge({
    workspace_id: "ws_1",
    from_node_id: "node_a",
    to_node_id: "node_b",
  });

  assert.equal(invocations[0].params.action.type, "edge.create");
  assert.equal(invocations[0].params.action.from_node_id, "node_a");
  assert.equal(invocations[0].params.action.to_node_id, "node_b");
  assert.deepEqual(result, { edge: { edge_id: "edge_1" } });
});
