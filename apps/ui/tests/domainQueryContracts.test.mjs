import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const { listEnvironments, listPaneSnapshots, listTemplates } = await import("../src/lib/domainQueryContracts.ts");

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

test("listEnvironments unwraps query envelope payload", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            environments: [{ env_id: "env_1" }],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await listEnvironments();

  assert.deepEqual(invocations, [{ method: "env.list", params: {} }]);
  assert.deepEqual(result, { ok: true, environments: [{ env_id: "env_1" }] });
});

test("listTemplates unwraps query envelope payload", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            built_in: [],
            user: [],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await listTemplates();

  assert.deepEqual(invocations, [{ method: "share.templates.list", params: {} }]);
  assert.deepEqual(result, { ok: true, built_in: [], user: [] });
});

test("listPaneSnapshots unwraps query envelope payload", async () => {
  const invocations = [];
  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            rows: [{ snapshot_id: "snap_1" }],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await listPaneSnapshots("pane_1");

  assert.deepEqual(invocations, [{ method: "snapshot.pane.list", params: { pane_id: "pane_1" } }]);
  assert.deepEqual(result, { ok: true, rows: [{ snapshot_id: "snap_1" }] });
});
