import { test } from "node:test";
import assert from "node:assert/strict";

const { dispatchNativeUiMessage } = await import("../src/lib/nativeUiMessageDispatch.ts");

test("dispatchNativeUiMessage routes known messages to matching handlers", () => {
  const seen = [];

  dispatchNativeUiMessage(
    { type: "popup-open-url", payload: { url: "https://example.com", opener_pane_id: "pane-1" } },
    {
      onPopupOpenUrl: (message) => {
        seen.push([message.type, message.payload.url, message.payload.opener_pane_id]);
      },
      onUnknownMessage: () => {
        throw new Error("should not dispatch known popup message as unknown");
      },
    }
  );

  dispatchNativeUiMessage(
    {
      type: "live-state-changed",
      payload: {
        removed: false,
        state: {
          pane_id: "pane-1",
          tab_id: "tab-1",
          url: "https://example.com",
          title: "Example",
          can_go_back: false,
          can_go_forward: false,
          loading: false,
          attached: true,
          attached_count: 1,
          attach_generation: 3,
        },
      },
    },
    {
      onLiveStateChanged: (message) => {
        seen.push([message.type, message.payload.state?.pane_id, message.payload.removed]);
      },
    }
  );

  assert.deepEqual(seen, [
    ["popup-open-url", "https://example.com", "pane-1"],
    ["live-state-changed", "pane-1", false],
  ]);
});

test("dispatchNativeUiMessage falls back to unknown handler for unrecognized messages", () => {
  const unknown = [];

  dispatchNativeUiMessage(
    { type: "mystery-message", payload: { answer: 42 } },
    {
      onUnknownMessage: (message) => {
        unknown.push(message);
      },
    }
  );

  assert.deepEqual(unknown, [{ type: "mystery-message", payload: { answer: 42 } }]);
});
