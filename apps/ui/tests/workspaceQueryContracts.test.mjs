import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  getWorkspace,
  getWorkspaceBlock,
  getWorkspaceIndexerStatus,
  getWorkspaceLogEventPayload,
  getWorkspaceOpStatus,
  getWorkspaceRunDetail,
  getWorkspaceSchema,
  getWorkspaceView,
  listWorkspaceChildren,
  listWorkspaces,
  listWorkspaceSchemas,
  listWorkspaceViews,
  queryWorkspaceRuns,
  queryWorkspaceView,
} = await import("../src/lib/workspaceQueryContracts.ts");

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

test("listWorkspaceSchemas unwraps query envelope payload", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            rows: [{ schema_id: "runs" }],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await listWorkspaceSchemas();

  assert.deepEqual(invocations, [
    {
      method: "workspace.listSchemas",
      params: {},
    },
  ]);
  assert.deepEqual(result, { ok: true, rows: [{ schema_id: "runs" }] });
});

test("workspace query helpers preserve domain methods while using envelope payloads", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "query",
          payload: {
            ok: true,
            rows: [],
            events: [],
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await listWorkspaceViews("runs");
  await listWorkspaces();
  await getWorkspace("ws_1");
  await getWorkspaceSchema("runs");
  await getWorkspaceView("runs_all");
  await queryWorkspaceView({ view_id: "runs_all", cursor: { updated_at: 1, id: "a" } });
  await listWorkspaceChildren("block_1");
  await queryWorkspaceRuns({ status: "running" });
  await getWorkspaceRunDetail({ run_id: "run_1", events_limit: 100 });
  await getWorkspaceBlock("block_2");
  await getWorkspaceOpStatus("op_1");
  await getWorkspaceIndexerStatus();
  await getWorkspaceLogEventPayload("evt_1");

  assert.deepEqual(invocations, [
    {
      method: "workspace.listViews",
      params: { schema_id: "runs" },
    },
    {
      method: "workspace.list",
      params: {},
    },
    {
      method: "workspace.get",
      params: { workspace_id: "ws_1" },
    },
    {
      method: "workspace.getSchema",
      params: { schema_id: "runs" },
    },
    {
      method: "workspace.getView",
      params: { view_id: "runs_all" },
    },
    {
      method: "workspace.queryView",
      params: { view_id: "runs_all", cursor: { updated_at: 1, id: "a" } },
    },
    {
      method: "workspace.listChildren",
      params: { parent_id: "block_1" },
    },
    {
      method: "workspace.queryRuns",
      params: { status: "running" },
    },
    {
      method: "workspace.getRunDetail",
      params: { run_id: "run_1", events_limit: 100 },
    },
    {
      method: "workspace.getBlock",
      params: { block_id: "block_2" },
    },
    {
      method: "workspace.getOpStatus",
      params: { op_id: "op_1" },
    },
    {
      method: "workspace.getIndexerStatus",
      params: {},
    },
    {
      method: "workspace.getLogEventPayload",
      params: { event_id: "evt_1" },
    },
  ]);
});
