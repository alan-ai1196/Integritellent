import { test } from "node:test";
import assert from "node:assert/strict";

const {
    normalizeUrlOpenAction,
    runUrlOpenAction,
} = await import("../src/lib/urlOpenActions.ts");

test("normalizeUrlOpenAction trims url and anchor text", () => {
    const normalized = normalizeUrlOpenAction({
        source: "link-click",
        url: "  https://example.com/path  ",
        openerPaneId: "pane-1",
        anchorText: "  docs  ",
    });

    assert.deepEqual(normalized, {
        source: "link-click",
        url: "https://example.com/path",
        openerPaneId: "pane-1",
        anchorText: "docs",
    });
});

test("runUrlOpenAction routes popup and link clicks through the same child-pane path", async () => {
    const calls = [];

    await runUrlOpenAction(
        {
            source: "link-click",
            url: "https://example.com/child",
            openerPaneId: "pane-1",
            anchorText: "Read more",
        },
        {
            linkOpenMode: "child",
            findPaneById: (paneId) => (paneId === "pane-1" ? { pane_id: paneId } : null),
            openInCurrentPane: async () => {
                calls.push(["openHere"]);
            },
            createTab: async (url, openerPaneId) => {
                calls.push(["createTab", url, openerPaneId]);
                return { pane: { pane_id: "pane-2" }, tab: { tab_id: "tab-2" } };
            },
            createReferenceEdge: async (openerPane, childPane, url, anchorText) => {
                calls.push(["edge", openerPane.pane_id, childPane.pane_id, url, anchorText]);
            },
            openExternalUrl: async () => {
                calls.push(["external"]);
            },
        }
    );

    assert.deepEqual(calls, [
        ["createTab", "https://example.com/child", "pane-1"],
        ["edge", "pane-1", "pane-2", "https://example.com/child", "Read more"],
    ]);
});

test("runUrlOpenAction routes open-here and external requests to their dedicated handlers", async () => {
    const calls = [];

    await runUrlOpenAction(
        {
            source: "popup",
            url: "https://example.com/here",
            openerPaneId: "pane-7",
        },
        {
            linkOpenMode: "here",
            findPaneById: () => null,
            openInCurrentPane: async (url, openerPaneId) => {
                calls.push(["openHere", url, openerPaneId]);
            },
            createTab: async () => {
                calls.push(["createTab"]);
                return null;
            },
            createReferenceEdge: async () => {
                calls.push(["edge"]);
            },
            openExternalUrl: async () => {
                calls.push(["external"]);
            },
        }
    );

    await runUrlOpenAction(
        {
            source: "external",
            url: "https://example.com/external",
        },
        {
            linkOpenMode: "child",
            findPaneById: () => null,
            openInCurrentPane: async () => {
                calls.push(["openHereUnexpected"]);
            },
            createTab: async () => {
                calls.push(["createTabUnexpected"]);
                return null;
            },
            createReferenceEdge: async () => {
                calls.push(["edgeUnexpected"]);
            },
            openExternalUrl: async (url) => {
                calls.push(["external", url]);
            },
        }
    );

    assert.deepEqual(calls, [
        ["openHere", "https://example.com/here", "pane-7"],
        ["external", "https://example.com/external"],
    ]);
});
