import test from "node:test";
import assert from "node:assert/strict";

import { initialPaneTitle, parsePaneUrl } from "../src/routing/paneUrl.ts";

test("parse web URL", () => {
  const route = parsePaneUrl("https://example.com/docs?a=1#top");
  assert.equal(route.kind, "web");
  if (route.kind !== "web") return;
  assert.equal(route.scheme, "https");
  assert.equal(route.host, "example.com");
});

test("parse internal app URL", () => {
  const route = parsePaneUrl("app://workspace-manager/list?compact=1#pane");
  assert.equal(route.kind, "internal");
  if (route.kind !== "internal") return;
  assert.equal(route.page, "workspace-manager");
  assert.deepEqual(route.path, ["list"]);
  assert.equal(route.query.get("compact"), "1");
  assert.equal(route.hash, "pane");
});

test("parse plugin URL", () => {
  const route = parsePaneUrl("plugin://com.integritellent.sample/home?x=1");
  assert.equal(route.kind, "plugin");
  if (route.kind !== "plugin") return;
  assert.equal(route.pluginId, "com.integritellent.sample");
  assert.deepEqual(route.route, ["home"]);
  assert.equal(route.query.get("x"), "1");
});

test("reject invalid app path segment", () => {
  const route = parsePaneUrl("app://workspace-manager/BadPath");
  assert.equal(route.kind, "invalid");
});

test("derive useful initial titles for internal and plugin panes", () => {
  assert.equal(initialPaneTitle("app://newtab"), "New Pane");
  assert.equal(initialPaneTitle("app://workspace-manager"), "Workspace Manager");
  assert.equal(initialPaneTitle("app://settings"), "Settings");
  assert.equal(initialPaneTitle("app://env/select?target=app%3A%2F%2Fnewtab"), "Environment Picker");
  assert.equal(initialPaneTitle("app://env/manager"), "Environment Manager");
  assert.equal(initialPaneTitle("app://custom-tool"), "app://custom-tool");
  assert.equal(initialPaneTitle("plugin://com.integritellent.sample/home"), "plugin://com.integritellent.sample");
  assert.equal(initialPaneTitle("https://example.com"), "New Pane");
});

