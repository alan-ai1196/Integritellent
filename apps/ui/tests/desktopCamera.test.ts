import assert from "node:assert/strict";
import test from "node:test";

import {
  createDesktopCamera,
  panDesktopCamera,
  screenToWorld,
  worldToScreen,
  zoomDesktopCameraAt,
} from "../src/desktop/camera.ts";

test("camera world/screen transforms are inverse", () => {
  const camera = createDesktopCamera({ x: 120, y: -40, zoom: 1.5 });
  const world = { x: 400, y: 240 };
  const screen = worldToScreen(world, camera);
  const recovered = screenToWorld(screen, camera);
  assert.equal(Math.round(recovered.x), world.x);
  assert.equal(Math.round(recovered.y), world.y);
});

test("camera pan shifts world origin", () => {
  const camera = createDesktopCamera({ x: 0, y: 0, zoom: 1 });
  const next = panDesktopCamera(camera, 30, -20);
  assert.equal(next.x, 30);
  assert.equal(next.y, -20);
});

test("camera zoom anchors world position under cursor", () => {
  const camera = createDesktopCamera({ x: 20, y: 10, zoom: 1 });
  const anchor = { x: 250, y: 200 };
  const worldBefore = screenToWorld(anchor, camera);
  const next = zoomDesktopCameraAt(camera, 1.25, anchor);
  const worldAfter = screenToWorld(anchor, next);
  assert.equal(Math.round(worldBefore.x), Math.round(worldAfter.x));
  assert.equal(Math.round(worldBefore.y), Math.round(worldAfter.y));
});
