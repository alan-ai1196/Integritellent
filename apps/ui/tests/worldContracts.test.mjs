import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const { callWorldAction, callWorldStateQuery, unwrapEnvelopePayload } = await import(
  "../src/lib/worldContracts.ts"
);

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

test("unwrapEnvelopePayload returns nested payload for envelope responses", () => {
  const payload = unwrapEnvelopePayload({
    message_type: "query",
    payload: { ok: true, workspace_id: "ws_1" },
  });

  assert.deepEqual(payload, { ok: true, workspace_id: "ws_1" });
});

test("callWorldStateQuery unwraps query envelope payload", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: { ok: true, workspace_id: "ws_42" },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await callWorldStateQuery({
    workspace_id: "ws_42",
    correlation_id: "corr_query_42",
    causation_id: "cause_query_42",
    trace_id: "trace_query_42",
  });

  assert.deepEqual(invocations, [
    {
      method: "world.state.query",
      params: {
        workspace_id: "ws_42",
        correlation_id: "corr_query_42",
        causation_id: "cause_query_42",
        trace_id: "trace_query_42",
      },
    },
  ]);
  assert.deepEqual(result, { ok: true, workspace_id: "ws_42" });
});

test("callWorldAction unwraps command result payload", async () => {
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

  const result = await callWorldAction({
    type: "node.create",
    workspace_id: "ws_1",
    correlation_id: "corr_action_1",
    causation_id: "cause_action_1",
    trace_id: "trace_action_1",
  });

  assert.deepEqual(invocations, [
    {
      method: "world.action.apply",
      params: {
        action: {
          type: "node.create",
          workspace_id: "ws_1",
          correlation_id: "corr_action_1",
        },
        correlation_id: "corr_action_1",
        causation_id: "cause_action_1",
        trace_id: "trace_action_1",
      },
    },
  ]);
  assert.deepEqual(result, { node: { node_id: "node_1" } });
});

test("callWorldAction throws on envelope command failure", async () => {
  setTestWindow({
    nativeBridge: {
      call: async () => ({
        message_type: "command",
        payload: {
          ok: false,
          error: "node.update failed",
          error_code: 409,
        },
      }),
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await assert.rejects(
    () => callWorldAction({ type: "node.update", node_id: "missing" }),
    /node\.update failed/
  );
});
