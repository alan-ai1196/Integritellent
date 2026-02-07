import assert from "node:assert/strict";
import test from "node:test";

import {
  hitTestEdge,
  hitTestIcon,
  hitTestPane,
  isBlankDesktopPress,
} from "../src/desktop/hitTest.ts";

test("pane hit-test returns top-most by z-index", () => {
  const hit = hitTestPane(
    { x: 80, y: 80 },
    [
      { id: "back", x: 20, y: 20, w: 120, h: 120, zIndex: 1 },
      { id: "front", x: 60, y: 60, w: 120, h: 120, zIndex: 2 },
    ]
  );
  assert.ok(hit);
  assert.equal(hit?.id, "front");
});

test("icon hit-test returns match", () => {
  const hit = hitTestIcon(
    { x: 30, y: 32 },
    [{ id: "icon-a", x: 10, y: 10, w: 40, h: 40 }]
  );
  assert.ok(hit);
  assert.equal(hit?.id, "icon-a");
});

test("edge hit-test blocks panning near segment", () => {
  const edge = hitTestEdge(
    { x: 52, y: 51 },
    [{ id: "edge-1", from: { x: 10, y: 10 }, to: { x: 100, y: 100 } }],
    6
  );
  assert.ok(edge);
  assert.equal(edge?.id, "edge-1");

  const blank = isBlankDesktopPress({
    point: { x: 52, y: 51 },
    panes: [],
    icons: [],
    edges: [{ id: "edge-1", from: { x: 10, y: 10 }, to: { x: 100, y: 100 } }],
    edgeThresholdPx: 6,
  });
  assert.equal(blank, false);
});
