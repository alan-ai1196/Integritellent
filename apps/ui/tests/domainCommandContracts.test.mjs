import { afterEach, test } from "node:test";
import assert from "node:assert/strict";

const {
  callDomainCommand,
  switchWorkspaceCommand,
} = await import("../src/lib/domainCommandContracts.ts");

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

test("callDomainCommand sends explicit domain command through envelope helper", async () => {
  const invocations = [];

  setTestWindow({
    nativeBridge: {
      call: async (method, params) => {
        invocations.push({ method, params });
        return {
          message_type: "command",
          payload: {
            ok: true,
            workspace: { workspace_id: "ws_1" },
          },
        };
      },
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  const result = await callDomainCommand("workspace.create", { name: "New workspace" });

  assert.equal(invocations.length, 1);
  assert.equal(invocations[0].method, "workspace.create");
  assert.equal(invocations[0].params.name, "New workspace");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, {
    ok: true,
    workspace: { workspace_id: "ws_1" },
  });
});

test("callDomainCommand throws on command envelope failure payload", async () => {
  setTestWindow({
    nativeBridge: {
      call: async () => ({
        message_type: "command",
        payload: {
          ok: false,
          error: "workspace.copy failed",
        },
      }),
    },
    setTimeout: globalThis.setTimeout,
    clearTimeout: globalThis.clearTimeout,
  });

  await assert.rejects(
    () => callDomainCommand("workspace.copy", { workspace_id: "ws_1" }),
    /workspace\.copy failed/
  );
});

test("switchWorkspaceCommand forwards through typed domain wrapper", async () => {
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

  const result = await switchWorkspaceCommand("ws_9");

  assert.equal(invocations[0].method, "workspace.switch");
  assert.equal(invocations[0].params.workspace_id, "ws_9");
  assert.equal(typeof invocations[0].params.correlation_id, "string");
  assert.equal(typeof invocations[0].params.trace_id, "string");
  assert.deepEqual(result, { ok: true });
});
