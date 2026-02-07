import test from "node:test";
import assert from "node:assert/strict";

import {
  applySearchEngineTemplate,
  buildNavigationQuery,
  isLikelyUrlInput,
  rankDockMatches,
} from "../src/dock/commandDock.ts";

test("isLikelyUrlInput detects absolute and host-like URLs", () => {
  assert.equal(isLikelyUrlInput("https://example.com"), true);
  assert.equal(isLikelyUrlInput("app://workspace-manager"), true);
  assert.equal(isLikelyUrlInput("example.com/docs"), true);
  assert.equal(isLikelyUrlInput("not a url"), false);
});

test("buildNavigationQuery truncates by cap", () => {
  const q = "x".repeat(700);
  const out = buildNavigationQuery(q, 512);
  assert.equal(out.truncated, true);
  assert.equal(out.queryForNav.length, 512);
  assert.equal(out.maxChars, 512);
});

test("applySearchEngineTemplate fills {query}", () => {
  const out = applySearchEngineTemplate(
    "https://duckduckgo.com/?q={query}",
    "hello world"
  );
  assert.equal(out, "https://duckduckgo.com/?q=hello%20world");
});

test("rankDockMatches enforces prefix + mru then lexicographic", () => {
  const results = rankDockMatches(
    [
      { id: "workspace", label: "Workspace Manager" },
      { id: "settings", label: "Settings" },
      { id: "snapshot", label: "Snapshot Workspace" },
    ],
    "s",
    ["snapshot"]
  );
  assert.deepEqual(
    results.map((item) => item.id),
    ["snapshot", "settings"]
  );
});
