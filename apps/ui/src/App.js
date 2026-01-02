import { jsx as _jsx, jsxs as _jsxs, Fragment as _Fragment } from "react/jsx-runtime";
import { useEffect, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";
const tabs = ["Video", "Doc", "Web", "Notes", "Adapters", "Workspace", "Logs"];
function parseValueJson(valueJson) {
    if (!valueJson)
        return null;
    try {
        return JSON.parse(valueJson);
    }
    catch {
        return null;
    }
}
function propString(props, key) {
    const raw = props[key]?.value_json;
    const parsed = parseValueJson(raw);
    return typeof parsed === "string" ? parsed : "";
}
function propNumber(props, key) {
    const raw = props[key]?.value_json;
    const parsed = parseValueJson(raw);
    return typeof parsed === "number" ? parsed : null;
}
function formatTs(ms) {
    if (!ms)
        return "";
    const d = new Date(ms);
    return d.toLocaleString();
}
function shortText(value, max = 32) {
    if (value.length <= max)
        return value;
    return `${value.slice(0, max - 3)}...`;
}
function parseSchemaJson(raw) {
    if (!raw)
        return null;
    try {
        return JSON.parse(raw);
    }
    catch {
        return null;
    }
}
function columnLabel(key) {
    switch (key) {
        case "_title":
            return "Title";
        case "_status":
            return "Status";
        case "_origin":
            return "Origin";
        case "_url":
            return "URL";
        case "_started_at":
            return "Started";
        case "_ended_at":
            return "Ended";
        default:
            return key.startsWith("_") ? key.slice(1) : key;
    }
}
const systemPreviewKeys = [
    "_title",
    "_status",
    "_reason",
    "_error",
    "_origin",
    "_url",
    "_started_at",
    "_ended_at"
];
function formatPreviewValue(key, props) {
    const raw = props[key]?.value_json;
    const parsed = parseValueJson(raw);
    if (parsed === null || parsed === undefined)
        return null;
    if ((key === "_started_at" || key === "_ended_at") && typeof parsed === "number") {
        return formatTs(parsed);
    }
    if (typeof parsed === "string") {
        return parsed.length ? shortText(parsed, 80) : "(empty)";
    }
    if (typeof parsed === "number" || typeof parsed === "boolean") {
        return String(parsed);
    }
    return shortText(JSON.stringify(parsed), 80);
}
function buildPreviewEntries(props) {
    const entries = [];
    for (const key of systemPreviewKeys) {
        const value = formatPreviewValue(key, props);
        if (value === null)
            continue;
        entries.push({ key, label: columnLabel(key), value });
    }
    return entries;
}
function formatViewValue(value, valueType) {
    if (value === null || value === undefined)
        return "-";
    if (valueType === "timestamp" && typeof value === "number") {
        return formatTs(value);
    }
    if (typeof value === "string") {
        return shortText(value, 36);
    }
    if (typeof value === "number") {
        return value.toString();
    }
    return shortText(JSON.stringify(value), 36);
}
function makeTextProp(value) {
    return { value_type: "text", value_json: JSON.stringify(value ?? "") };
}
export function App() {
    const [activeTab, setActiveTab] = useState("Web");
    const [url, setUrl] = useState("http://localhost:5174/?v=v1");
    const [nativeStatus, setNativeStatus] = useState("connecting…");
    const [snapshotJson, setSnapshotJson] = useState("");
    const [interactablesJson, setInteractablesJson] = useState("");
    const [adapterRunJson, setAdapterRunJson] = useState("");
    const [adapterRunObj, setAdapterRunObj] = useState(null);
    const [lastAdapterStartUrl, setLastAdapterStartUrl] = useState("");
    const [logsJson, setLogsJson] = useState("");
    const [logFilter, setLogFilter] = useState("");
    const [rebuildFilter, setRebuildFilter] = useState("");
    const [safeOverride, setSafeOverride] = useState(false);
    const [snapshotNote, setSnapshotNote] = useState("");
    const [snapshotModalOpen, setSnapshotModalOpen] = useState(false);
    const [snapshotBusy, setSnapshotBusy] = useState(false);
    const [snapshotError, setSnapshotError] = useState("");
    const [snapshotLastId, setSnapshotLastId] = useState("");
    const [restoreBusy, setRestoreBusy] = useState(false);
    const [restoreError, setRestoreError] = useState("");
    const [restoreResult, setRestoreResult] = useState(null);
    const [snapshotRows, setSnapshotRows] = useState([]);
    const [snapshotLoading, setSnapshotLoading] = useState(false);
    const [snapshotListError, setSnapshotListError] = useState("");
    const [workspaceSchemas, setWorkspaceSchemas] = useState([]);
    const [workspaceViews, setWorkspaceViews] = useState([]);
    const [workspaceViewId, setWorkspaceViewId] = useState("");
    const [workspaceViewName, setWorkspaceViewName] = useState("Runs");
    const [workspaceColumns, setWorkspaceColumns] = useState([]);
    const [workspaceRows, setWorkspaceRows] = useState([]);
    const [workspaceNextCursor, setWorkspaceNextCursor] = useState(null);
    const [workspacePropTypes, setWorkspacePropTypes] = useState({});
    const [workspaceLoading, setWorkspaceLoading] = useState(false);
    const [workspaceError, setWorkspaceError] = useState("");
    const [reindexFromBeginning, setReindexFromBeginning] = useState(false);
    const [indexerStatus, setIndexerStatus] = useState(null);
    const [indexerStatusError, setIndexerStatusError] = useState("");
    const [pagesViewId, setPagesViewId] = useState("");
    const [pagesColumns, setPagesColumns] = useState([]);
    const [pagesRows, setPagesRows] = useState([]);
    const [pagesLoading, setPagesLoading] = useState(false);
    const [pagesError, setPagesError] = useState("");
    const [selectedPageId, setSelectedPageId] = useState("");
    const [pageTitle, setPageTitle] = useState("");
    const [pageChildren, setPageChildren] = useState([]);
    const [pageChildrenLoading, setPageChildrenLoading] = useState(false);
    const [pageChildrenError, setPageChildrenError] = useState("");
    const [systemBlockExpanded, setSystemBlockExpanded] = useState({});
    const [systemBlockDetails, setSystemBlockDetails] = useState({});
    const [selectedRunId, setSelectedRunId] = useState("");
    const [runDetail, setRunDetail] = useState(null);
    const [runDetailLoading, setRunDetailLoading] = useState(false);
    const [runDetailError, setRunDetailError] = useState("");
    const [selectedEventId, setSelectedEventId] = useState("");
    const [eventPayload, setEventPayload] = useState(null);
    const [eventPayloadLoading, setEventPayloadLoading] = useState(false);
    const [eventPayloadError, setEventPayloadError] = useState("");
    const workspaceRootId = "page_home";
    useEffect(() => {
        (async () => {
            try {
                const resp = await nativeCall("ping");
                setNativeStatus(resp.ok ? `connected (native ${resp.version ?? "?"})` : "not ok");
            }
            catch (e) {
                setNativeStatus(`native unavailable: ${e.message}`);
            }
        })();
    }, []);
    useEffect(() => {
        if (activeTab !== "Logs")
            return;
        let alive = true;
        const tick = async () => {
            try {
                const r = await nativeCall("tailLogs", { max_lines: 200, filter: logFilter });
                if (alive)
                    setLogsJson(JSON.stringify(r, null, 2));
            }
            catch (e) {
                if (alive)
                    setLogsJson(`tailLogs failed: ${e.message}`);
            }
        };
        const id = window.setInterval(tick, 800);
        void tick();
        return () => {
            alive = false;
            window.clearInterval(id);
        };
    }, [activeTab, logFilter]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        let alive = true;
        setWorkspaceLoading(true);
        setWorkspaceError("");
        (async () => {
            try {
                const schemaResp = await nativeCall("workspace.listSchemas", {});
                if (!alive)
                    return;
                setWorkspaceSchemas(schemaResp.rows ?? []);
                const runsSchema = schemaResp.rows?.find((row) => row.schema_id === "runs");
                if (!runsSchema) {
                    throw new Error("runs schema not found");
                }
                const parsedSchema = parseSchemaJson(runsSchema.schema_json);
                const nextTypes = {};
                if (parsedSchema?.properties) {
                    for (const [key, value] of Object.entries(parsedSchema.properties)) {
                        if (value?.type) {
                            nextTypes[key] = value.type;
                        }
                    }
                }
                setWorkspacePropTypes(nextTypes);
                const viewsResp = await nativeCall("workspace.listViews", {
                    schema_id: "runs"
                });
                if (!alive)
                    return;
                setWorkspaceViews(viewsResp.rows ?? []);
                const defaultView = viewsResp.rows?.find((row) => row.view_id === "runs_all") ?? viewsResp.rows?.[0];
                if (!defaultView) {
                    throw new Error("runs views not found");
                }
                setWorkspaceViewId(defaultView.view_id);
                setWorkspaceViewName(defaultView.name ?? defaultView.view_id);
                const resp = await nativeCall("workspace.queryView", {
                    view_id: defaultView.view_id
                });
                if (!alive)
                    return;
                setWorkspaceColumns(resp.columns ?? []);
                setWorkspaceRows(resp.rows ?? []);
                setWorkspaceNextCursor(resp.next_cursor ?? null);
            }
            catch (e) {
                if (alive)
                    setWorkspaceError(e.message);
            }
            finally {
                if (alive)
                    setWorkspaceLoading(false);
            }
        })();
        return () => {
            alive = false;
        };
    }, [activeTab]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        let alive = true;
        setPagesLoading(true);
        setPagesError("");
        (async () => {
            try {
                const viewsResp = await nativeCall("workspace.listViews", {
                    schema_id: "pages"
                });
                if (!alive)
                    return;
                const defaultView = viewsResp.rows?.find((row) => row.view_id === "pages_all") ?? viewsResp.rows?.[0];
                if (!defaultView) {
                    throw new Error("pages view not found");
                }
                setPagesViewId(defaultView.view_id);
                const resp = await nativeCall("workspace.queryView", {
                    view_id: defaultView.view_id
                });
                if (!alive)
                    return;
                setPagesColumns(resp.columns ?? []);
                setPagesRows(resp.rows ?? []);
                if (!selectedPageId && resp.rows?.length) {
                    setSelectedPageId(resp.rows[0].block_id);
                }
            }
            catch (e) {
                if (alive)
                    setPagesError(e.message);
            }
            finally {
                if (alive)
                    setPagesLoading(false);
            }
        })();
        return () => {
            alive = false;
        };
    }, [activeTab]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        refreshSnapshots();
    }, [activeTab]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        let alive = true;
        const tick = async () => {
            try {
                const resp = await nativeCall("workspace.getIndexerStatus", {});
                if (!alive)
                    return;
                setIndexerStatus(resp);
                setIndexerStatusError("");
            }
            catch (e) {
                if (!alive)
                    return;
                setIndexerStatusError(e.message);
            }
        };
        const id = window.setInterval(tick, 1000);
        void tick();
        return () => {
            alive = false;
            window.clearInterval(id);
        };
    }, [activeTab]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        if (!selectedPageId) {
            setPageChildren([]);
            setPageTitle("");
            return;
        }
        let alive = true;
        setPageChildrenLoading(true);
        setPageChildrenError("");
        const currentRow = pagesRows.find((row) => row.block_id === selectedPageId);
        if (currentRow) {
            setPageTitle(typeof currentRow.values?._title === "string" ? currentRow.values._title : "");
        }
        nativeCall("workspace.listChildren", {
            parent_id: selectedPageId
        })
            .then((resp) => {
            if (!alive)
                return;
            setPageChildren(resp.rows ?? []);
        })
            .catch((e) => {
            if (alive)
                setPageChildrenError(e.message);
        })
            .finally(() => {
            if (alive)
                setPageChildrenLoading(false);
        });
        return () => {
            alive = false;
        };
    }, [activeTab, selectedPageId, pagesRows]);
    useEffect(() => {
        setSystemBlockExpanded({});
        setSystemBlockDetails({});
    }, [selectedPageId]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        if (!selectedRunId)
            return;
        let alive = true;
        setRunDetailLoading(true);
        setRunDetailError("");
        nativeCall("workspace.getRunDetail", {
            run_id: selectedRunId,
            events_limit: 100
        })
            .then((resp) => {
            if (!alive)
                return;
            setRunDetail(resp);
            setSelectedEventId("");
            setEventPayload(null);
            setEventPayloadError("");
        })
            .catch((e) => {
            if (!alive)
                return;
            setRunDetail(null);
            setRunDetailError(e.message);
        })
            .finally(() => {
            if (alive)
                setRunDetailLoading(false);
        });
        return () => {
            alive = false;
        };
    }, [activeTab, selectedRunId]);
    const tabContent = (() => {
        switch (activeTab) {
            case "Web":
                return (_jsxs("div", { className: "card", children: [_jsx("div", { children: "WebPanel \u63A7\u5236\uFF08MVP\uFF09" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "\u4F7F\u7528\u4E0A\u65B9\u8F93\u5165\u6846\u4E0E\u6309\u94AE\u628A URL \u6253\u5F00\u5230\u53F3\u4FA7 WebPanel\u3002" }), _jsxs("div", { style: { display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }, children: [_jsx("button", { onClick: async () => {
                                        const r = await nativeCall("getSnapshot");
                                        setSnapshotJson(JSON.stringify(r, null, 2));
                                    }, children: "getSnapshot" }), _jsx("button", { onClick: async () => {
                                        const r = await nativeCall("listInteractables");
                                        setInteractablesJson(JSON.stringify(r, null, 2));
                                    }, children: "listInteractables" })] }), snapshotJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: snapshotJson })) : null, interactablesJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: interactablesJson })) : null] }));
            case "Workspace": {
                const runProps = runDetail?.run?.properties ?? {};
                const runTitle = runDetail ? propString(runProps, "_title") || runDetail.run.block.id : "";
                const runStatus = runDetail ? propString(runProps, "_status") : "";
                const runOrigin = runDetail ? propString(runProps, "_origin") : "";
                const runUrl = runDetail ? propString(runProps, "_url") : "";
                const runStarted = runDetail ? propNumber(runProps, "_started_at") : null;
                const runEnded = runDetail ? propNumber(runProps, "_ended_at") : null;
                const runColumns = workspaceColumns.length ? workspaceColumns : ["_title"];
                const runGridStyle = {
                    gridTemplateColumns: `repeat(${runColumns.length}, minmax(0, 1fr))`
                };
                const pageColumns = pagesColumns.length ? pagesColumns : ["_title"];
                const pageGridStyle = {
                    gridTemplateColumns: `repeat(${pageColumns.length}, minmax(0, 1fr))`
                };
                const indexerState = indexerStatus?.state ?? (indexerStatusError ? "error" : "unknown");
                const indexerLastIndex = indexerStatus?.last_index_time ?? 0;
                const indexerOffset = indexerStatus?.last_offset ?? 0;
                const indexerError = indexerStatusError || indexerStatus?.last_error || "";
                return (_jsxs("div", { className: "workspace-grid", children: [_jsxs("div", { className: "workspace-column", children: [_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Snapshots" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => {
                                                    setSnapshotError("");
                                                    setSnapshotModalOpen(true);
                                                }, disabled: snapshotBusy, children: snapshotBusy ? "Freezing..." : "Freeze Snapshot" }), _jsx("button", { onClick: () => void restoreSnapshot(snapshotLastId), disabled: !snapshotLastId || restoreBusy, children: restoreBusy ? "Restoring..." : "Restore Last" }), _jsx("button", { onClick: () => void refreshSnapshots(), disabled: snapshotLoading, children: "Refresh" })] }), snapshotLastId ? (_jsxs("div", { className: "muted", children: ["Last snapshot: ", _jsx("span", { className: "mono", children: shortText(snapshotLastId, 18) })] })) : (_jsx("div", { className: "muted", children: "Capture layout + url + scroll for the WebPanel." })), snapshotError ? _jsx("div", { className: "muted", children: snapshotError }) : null, restoreError ? _jsx("div", { className: "muted", children: restoreError }) : null, restoreResult ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: [_jsxs("div", { children: ["Restore: ", restoreResult.overall_ok ? "ok" : "check failures"] }), restoreResult.results?.map((item) => (_jsxs("div", { children: [shortText(item.url || item.block_id, 48), " · nav ", item.navigated_ok ? "ok" : "fail", " · wait ", item.wait_ok ? "ok" : "fail", " · scroll ", item.scrolled_ok ? "ok" : "fail"] }, `${item.block_id}_${item.url}`)))] })) : null, snapshotLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, snapshotListError ? _jsx("div", { className: "muted", children: snapshotListError }) : null, _jsxs("div", { className: "snapshots-table", children: [_jsxs("div", { className: "snapshots-row snapshots-header", children: [_jsx("div", { className: "cell", children: "Created" }), _jsx("div", { className: "cell", children: "Kind" }), _jsx("div", { className: "cell", children: "Reason" }), _jsx("div", { className: "cell", children: "Note" }), _jsx("div", { className: "cell", children: "Pinned" }), _jsx("div", { className: "cell", children: "Actions" })] }), snapshotRows.map((row) => {
                                            const values = row.values ?? {};
                                            const pinned = Boolean(values._pinned);
                                            return (_jsxs("div", { className: "snapshots-row", children: [_jsx("div", { className: "cell", children: formatTs(row.updated_at) || "-" }), _jsx("div", { className: "cell", children: values._kind ?? "-" }), _jsx("div", { className: "cell", children: values._reason ?? "-" }), _jsx("div", { className: "cell", children: values._note ? shortText(values._note, 40) : "-" }), _jsx("div", { className: "cell", children: pinned ? "yes" : "-" }), _jsxs("div", { className: "cell", children: [_jsx("button", { onClick: () => void restoreSnapshot(row.block_id), children: "Restore" }), _jsx("button", { onClick: () => void pinSnapshot(row.block_id, !pinned), children: pinned ? "Unpin" : "Pin" }), _jsx("button", { onClick: () => void deleteSnapshot(row.block_id, pinned), children: "Delete" })] })] }, row.block_id));
                                        }), !snapshotRows.length && !snapshotLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No snapshots yet." })) : null] })] }), _jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Pages" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void refreshPages(), disabled: pagesLoading, children: "Refresh" })] }), pagesError ? _jsx("div", { className: "muted", children: pagesError }) : null, pagesLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, _jsxs("div", { className: "pages-table", children: [_jsx("div", { className: "pages-row pages-header", style: pageGridStyle, children: pageColumns.map((column) => (_jsx("div", { className: "cell", children: columnLabel(column) }, column))) }), pagesRows.map((row) => (_jsx("div", { className: `pages-row ${selectedPageId === row.block_id ? "active" : ""}`, style: pageGridStyle, onClick: () => setSelectedPageId(row.block_id), children: pageColumns.map((column) => {
                                                        const rawValue = row.values?.[column];
                                                        const value = column === "_title" && (rawValue === null || rawValue === undefined)
                                                            ? row.block_id
                                                            : rawValue;
                                                        return (_jsx("div", { className: "cell", children: formatViewValue(value) }, `${row.block_id}_${column}`));
                                                    }) }, row.block_id)))] }), !pagesRows.length && !pagesLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No pages yet." })) : null] }), _jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Runs" }), _jsx("span", { className: "muted", children: workspaceViewName }), _jsx("div", { className: "spacer" }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: reindexFromBeginning, onChange: (e) => setReindexFromBeginning(e.target.checked) }), _jsx("span", { children: "from beginning" })] }), _jsx("button", { onClick: () => void requestReindex(), disabled: workspaceLoading, children: "Reindex logs" }), _jsx("button", { onClick: () => void refreshRuns(), disabled: workspaceLoading, children: "Refresh" }), workspaceNextCursor ? (_jsx("button", { onClick: () => void loadMoreRuns(), disabled: workspaceLoading, children: "Load more" })) : null] }), workspaceError ? _jsx("div", { className: "muted", children: workspaceError }) : null, workspaceLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, _jsxs("div", { className: "runs-table", children: [_jsx("div", { className: "runs-row runs-header", style: runGridStyle, children: runColumns.map((column) => (_jsx("div", { className: "cell", children: columnLabel(column) }, column))) }), workspaceRows.map((row) => (_jsx("div", { className: `runs-row ${selectedRunId === row.block_id ? "active" : ""}`, style: runGridStyle, onClick: () => setSelectedRunId(row.block_id), children: runColumns.map((column) => {
                                                        const rawValue = row.values?.[column];
                                                        const value = column === "_title" && (rawValue === null || rawValue === undefined)
                                                            ? row.block_id
                                                            : rawValue;
                                                        return (_jsx("div", { className: "cell", children: formatViewValue(value, workspacePropTypes[column]) }, `${row.block_id}_${column}`));
                                                    }) }, row.block_id)))] }), !workspaceRows.length && !workspaceLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No runs indexed yet." })) : null] }), _jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Indexer status" }), _jsx("div", { className: "spacer" }), _jsx("span", { className: `status-pill ${indexerState}`, children: indexerState })] }), _jsxs("div", { className: "kv-grid indexer-grid", children: [_jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Last index" }), _jsx("span", { children: formatTs(indexerLastIndex) || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Last offset" }), _jsx("span", { children: indexerOffset })] })] }), indexerError ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: indexerError })) : null] })] }), _jsxs("div", { className: "workspace-column", children: [_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Page editor" }), _jsx("div", { className: "spacer" }), selectedPageId ? (_jsx("span", { className: "mono", children: shortText(selectedPageId, 18) })) : null] }), !selectedPageId ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Select a page to edit." })) : null, selectedPageId ? (_jsxs(_Fragment, { children: [_jsx("input", { className: "page-title-input", value: pageTitle, onChange: (e) => setPageTitle(e.target.value), onBlur: () => void savePageTitle(), placeholder: "Untitled" }), pageChildrenError ? _jsx("div", { className: "muted", children: pageChildrenError }) : null, pageChildrenLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, _jsx("div", { className: "page-blocks", children: pageChildren.map((child, index) => {
                                                        const props = child.properties ?? {};
                                                        const isParagraph = child.block.type === "paragraph";
                                                        const isCode = child.block.type === "code";
                                                        const isSystem = !isParagraph && !isCode;
                                                        const textValue = propString(props, "text");
                                                        const codeValue = propString(props, "code");
                                                        const langValue = propString(props, "language");
                                                        const systemDetail = systemBlockDetails[child.block.id];
                                                        const previewProps = systemDetail?.data?.properties ?? props;
                                                        const previewEntries = isSystem ? buildPreviewEntries(previewProps) : [];
                                                        const isExpanded = systemBlockExpanded[child.block.id] ?? false;
                                                        return (_jsx("div", { className: `page-block ${isSystem ? "system-block" : ""}`, children: isSystem ? (_jsxs(_Fragment, { children: [_jsxs("div", { className: "block-header", children: [_jsxs("span", { className: "system-block-title", children: ["System block: ", child.block.type] }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => {
                                                                                    const nextExpanded = !isExpanded;
                                                                                    setSystemBlockExpanded((prev) => ({
                                                                                        ...prev,
                                                                                        [child.block.id]: nextExpanded
                                                                                    }));
                                                                                    if (nextExpanded) {
                                                                                        void loadSystemBlock(child.block.id);
                                                                                    }
                                                                                }, children: isExpanded ? "Hide JSON" : "View JSON" })] }), _jsxs("div", { className: "system-block-body", children: [_jsxs("div", { className: "system-block-id", children: [_jsx("span", { className: "muted", children: "block_id" }), _jsx("span", { className: "mono", children: child.block.id }), _jsx("button", { className: "system-block-copy", onClick: () => void copyBlockId(child.block.id), children: "Copy" })] }), _jsxs("div", { className: "system-block-preview", children: [_jsx("div", { className: "muted", children: "Preview" }), previewEntries.length ? (previewEntries.map((entry) => (_jsxs("div", { className: "system-block-kv", children: [_jsx("span", { className: "muted", children: entry.label }), _jsx("span", { children: entry.value })] }, `${child.block.id}_${entry.key}`)))) : (_jsx("div", { className: "muted", children: "(no preview properties)" }))] }), isExpanded ? (_jsx("div", { className: "system-block-json", children: systemDetail?.loading
                                                                                    ? "loading..."
                                                                                    : systemDetail?.error
                                                                                        ? systemDetail.error
                                                                                        : systemDetail?.data
                                                                                            ? JSON.stringify(systemDetail.data.properties ?? {}, null, 2)
                                                                                            : "(no data)" })) : null] })] })) : (_jsxs(_Fragment, { children: [_jsxs("div", { className: "block-header", children: [_jsx("span", { className: "muted", children: child.block.type }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void moveChildBlock(child.block.id, index - 1), disabled: index === 0 || pageChildrenLoading, children: "Up" }), _jsx("button", { onClick: () => void moveChildBlock(child.block.id, index + 1), disabled: index >= pageChildren.length - 1 || pageChildrenLoading, children: "Down" }), _jsx("button", { onClick: () => void deleteChildBlock(child.block.id), disabled: pageChildrenLoading, children: "Delete" })] }), isParagraph ? (_jsx("textarea", { className: "page-textarea", value: textValue, onChange: (e) => updateChildLocal(child.block.id, "text", e.target.value), onBlur: (e) => void saveChildProp(child.block.id, "text", e.target.value), placeholder: "Write a paragraph..." })) : null, isCode ? (_jsxs(_Fragment, { children: [_jsx("input", { className: "page-code-lang", value: langValue, onChange: (e) => updateChildLocal(child.block.id, "language", e.target.value), onBlur: (e) => void saveChildProp(child.block.id, "language", e.target.value), placeholder: "language" }), _jsx("textarea", { className: "page-code", value: codeValue, onChange: (e) => updateChildLocal(child.block.id, "code", e.target.value), onBlur: (e) => void saveChildProp(child.block.id, "code", e.target.value), placeholder: "Code..." })] })) : null] })) }, child.block.id));
                                                    }) }), _jsxs("div", { className: "page-actions", children: [_jsx("button", { onClick: () => void addChildBlock("paragraph"), disabled: pageChildrenLoading, children: "Add paragraph" }), _jsx("button", { onClick: () => void addChildBlock("code"), disabled: pageChildrenLoading, children: "Add code" })] })] })) : null] }), _jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Run detail" }), _jsx("div", { className: "spacer" }), selectedRunId ? (_jsx("span", { className: "mono", children: shortText(selectedRunId, 18) })) : null] }), !selectedRunId ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Select a run to view details." })) : null, runDetailLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, runDetailError ? _jsx("div", { className: "muted", children: runDetailError }) : null, selectedRunId && runDetail ? (_jsxs(_Fragment, { children: [_jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Run" }), _jsxs("div", { className: "kv-grid", children: [_jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Title" }), _jsx("span", { children: runTitle || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Status" }), _jsx("span", { children: runStatus || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Origin" }), _jsx("span", { children: runOrigin || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "URL" }), _jsx("span", { children: shortText(runUrl || "-", 40) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Started" }), _jsx("span", { children: formatTs(runStarted) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Ended" }), _jsx("span", { children: formatTs(runEnded) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Updated" }), _jsx("span", { children: formatTs(runDetail.run.block.updated_at_ms) })] })] })] }), runDetail.rebuilds.length ? (_jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Rebuilds" }), _jsx("div", { className: "rebuild-list", children: runDetail.rebuilds.map((rebuild) => {
                                                                const props = rebuild.properties ?? {};
                                                                const title = propString(props, "_title") || rebuild.block.id;
                                                                const status = propString(props, "_status");
                                                                const reason = propString(props, "_reason");
                                                                const patch = propString(props, "_patch_summary");
                                                                return (_jsxs("div", { className: "rebuild-card", children: [_jsx("div", { className: "rebuild-title", children: shortText(title, 48) }), _jsxs("div", { className: "muted", children: ["status: ", status || "-"] }), reason ? (_jsxs("div", { className: "muted", children: ["reason: ", shortText(reason, 60)] })) : null, patch ? (_jsxs("div", { className: "muted", children: ["patch: ", shortText(patch, 60)] })) : null] }, rebuild.block.id));
                                                            }) })] })) : null, _jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Events" }), _jsxs("div", { className: "events-table", children: [_jsxs("div", { className: "events-row events-header", children: [_jsx("div", { className: "cell", children: "Time" }), _jsx("div", { className: "cell", children: "Type" }), _jsx("div", { className: "cell", children: "Summary" })] }), runDetail.events.map((event) => (_jsxs("div", { className: `events-row ${selectedEventId === event.event_id ? "active" : ""}`, onClick: () => void loadEventPayload(event.event_id), children: [_jsx("div", { className: "cell", children: formatTs(event.ts_ms) }), _jsx("div", { className: "cell", children: event.event_type }), _jsx("div", { className: "cell", children: shortText(event.summary || event.event_type, 64) })] }, event.event_id)))] }), runDetail.events_next_cursor ? (_jsx("button", { style: { marginTop: 8 }, onClick: () => void loadMoreEvents(), disabled: runDetailLoading, children: "Load more events" })) : null] }), _jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Payload" }), eventPayloadLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, eventPayloadError ? (_jsx("div", { className: "muted", children: eventPayloadError })) : null, eventPayload ? (_jsx("pre", { className: "mono payload-box", children: JSON.stringify(eventPayload.payload, null, 2) })) : (_jsx("div", { className: "muted", children: "Select an event to load payload." }))] })] })) : null] })] })] }));
            }
            case "Logs":
                return (_jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "ActionLog tail" }), _jsx("input", { style: { flex: 1 }, value: logFilter, onChange: (e) => setLogFilter(e.target.value), placeholder: "filter substring (optional)" })] }), logsJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: logsJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "waiting\u2026" }))] }));
            default:
                return (_jsxs("div", { className: "card", children: [_jsxs("div", { children: [activeTab, "\uFF08\u5360\u4F4D\uFF09"] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "MVP \u5C06\u9010\u6B65\u63A5\u5165 Adapter / REBUILD / Snapshot \u7B49\u80FD\u529B\u3002" })] }));
        }
    })();
    async function openUrl(nextUrl) {
        await nativeCall("openUrl", { url: nextUrl });
    }

    async function createSnapshot() {
        setSnapshotBusy(true);
        setSnapshotError("");
        try {
            const resp = await nativeCall("workspace.createSnapshot", snapshotNote ? { note: snapshotNote } : {});
            setSnapshotLastId(resp.snapshot_id ?? "");
            await refreshSnapshots();
            setSnapshotModalOpen(false);
            setSnapshotNote("");
        }
        catch (e) {
            setSnapshotError(e.message);
        }
        finally {
            setSnapshotBusy(false);
        }
    }

    async function restoreSnapshot(snapshotId) {
        if (!snapshotId)
            return;
        setRestoreBusy(true);
        setRestoreError("");
        try {
            const resp = await nativeCall("workspace.restoreSnapshot", {
                snapshot_id: snapshotId
            });
            setRestoreResult(resp);
        }
        catch (e) {
            setRestoreError(e.message);
            setRestoreResult(null);
        }
        finally {
            setRestoreBusy(false);
        }
    }

    async function refreshSnapshots() {
        setSnapshotLoading(true);
        setSnapshotListError("");
        try {
            const resp = await nativeCall("workspace.queryView", {
                view_id: "snapshots_all",
                workspace_id: workspaceRootId
            });
            setSnapshotRows(resp.rows ?? []);
        }
        catch (e) {
            setSnapshotListError(e.message);
        }
        finally {
            setSnapshotLoading(false);
        }
    }

    async function pinSnapshot(snapshotId, pinned) {
        if (!snapshotId)
            return;
        setSnapshotListError("");
        try {
            await nativeCall("workspace.pinSnapshot", { snapshot_id: snapshotId, pinned });
            await refreshSnapshots();
        }
        catch (e) {
            setSnapshotListError(e.message);
        }
    }

    async function deleteSnapshot(snapshotId, pinned) {
        if (!snapshotId)
            return;
        if (pinned && !window.confirm("This snapshot is pinned. Delete anyway?")) {
            return;
        }
        setSnapshotListError("");
        try {
            await nativeCall("workspace.deleteSnapshot", { snapshot_id: snapshotId });
            await refreshSnapshots();
        }
        catch (e) {
            setSnapshotListError(e.message);
        }
    }
    async function runAdapter(startUrl) {
        const r = await nativeCall("runAdapter", { adapter_id: "demo-site", start_url: startUrl });
        setLastAdapterStartUrl(startUrl);
        setAdapterRunObj(r);
        setAdapterRunJson(JSON.stringify(r, null, 2));
    }
    const rebuild = adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
    const rebuildCandidates = rebuild?.candidates ?? [];
    const rebuildRecommendations = rebuild?.recommendations ?? [];
    const reasonDetail = rebuild?.reason_detail ?? null;
    const partsMismatched = reasonDetail?.parts_mismatched ?? [];
    const partsMissing = reasonDetail?.parts_missing ?? [];
    const missingElements = reasonDetail?.missing_elements ?? [];
    const assertionsFailed = reasonDetail?.assertions_failed ?? [];
    async function applyRebuildChoice(c) {
        const rr = await nativeCall("rebuildAdapter", {
            adapter_id: rebuild.adapter_id,
            element_name: rebuild.element_name,
            role: c.role,
            name: c.name,
            start_url: lastAdapterStartUrl || url
        });
        setAdapterRunObj(rr);
        setAdapterRunJson(JSON.stringify(rr, null, 2));
    }
    async function refreshRuns() {
        if (!workspaceViewId)
            return;
        setWorkspaceLoading(true);
        setWorkspaceError("");
        try {
            const resp = await nativeCall("workspace.queryView", {
                view_id: workspaceViewId
            });
            setWorkspaceColumns(resp.columns ?? []);
            setWorkspaceRows(resp.rows ?? []);
            setWorkspaceNextCursor(resp.next_cursor ?? null);
        }
        catch (e) {
            setWorkspaceError(e.message);
        }
        finally {
            setWorkspaceLoading(false);
        }
    }
    async function loadMoreRuns() {
        if (!workspaceViewId || !workspaceNextCursor)
            return;
        setWorkspaceLoading(true);
        setWorkspaceError("");
        try {
            const resp = await nativeCall("workspace.queryView", {
                view_id: workspaceViewId,
                cursor: workspaceNextCursor
            });
            setWorkspaceRows((prev) => [...prev, ...(resp.rows ?? [])]);
            setWorkspaceNextCursor(resp.next_cursor ?? null);
        }
        catch (e) {
            setWorkspaceError(e.message);
        }
        finally {
            setWorkspaceLoading(false);
        }
    }
    async function requestReindex() {
        setWorkspaceError("");
        try {
            await nativeCall("workspace.reindex", { from_beginning: reindexFromBeginning });
        }
        catch (e) {
            setWorkspaceError(e.message);
        }
    }
    async function refreshPages() {
        if (!pagesViewId)
            return;
        setPagesLoading(true);
        setPagesError("");
        try {
            const resp = await nativeCall("workspace.queryView", {
                view_id: pagesViewId
            });
            setPagesColumns(resp.columns ?? []);
            setPagesRows(resp.rows ?? []);
        }
        catch (e) {
            setPagesError(e.message);
        }
        finally {
            setPagesLoading(false);
        }
    }
    async function reloadPageChildren() {
        if (!selectedPageId)
            return;
        setPageChildrenLoading(true);
        setPageChildrenError("");
        try {
            const resp = await nativeCall("workspace.listChildren", { parent_id: selectedPageId });
            setPageChildren(resp.rows ?? []);
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
        finally {
            setPageChildrenLoading(false);
        }
    }
    async function savePageTitle() {
        if (!selectedPageId)
            return;
        setPageChildrenError("");
        try {
            await nativeCall("workspace.updateBlock", {
                block_id: selectedPageId,
                patch: { _title: makeTextProp(pageTitle) }
            });
            setPagesRows((prev) => prev.map((row) => row.block_id === selectedPageId
                ? { ...row, values: { ...row.values, _title: pageTitle } }
                : row));
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
    }
    function updateChildLocal(blockId, key, value) {
        setPageChildren((prev) => prev.map((child) => {
            if (child.block.id !== blockId)
                return child;
            return {
                ...child,
                properties: { ...child.properties, [key]: makeTextProp(value) }
            };
        }));
    }
    async function saveChildProp(blockId, key, value) {
        try {
            await nativeCall("workspace.updateBlock", {
                block_id: blockId,
                patch: { [key]: makeTextProp(value) }
            });
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
    }
    async function copyBlockId(blockId) {
        try {
            await navigator.clipboard.writeText(blockId);
        }
        catch {
        }
    }
    async function loadSystemBlock(blockId) {
        if (systemBlockDetails[blockId]?.loading || systemBlockDetails[blockId]?.data) {
            return;
        }
        setSystemBlockDetails((prev) => ({
            ...prev,
            [blockId]: { loading: true }
        }));
        try {
            const resp = await nativeCall("workspace.getBlock", {
                block_id: blockId
            });
            setSystemBlockDetails((prev) => ({
                ...prev,
                [blockId]: { loading: false, data: { block: resp.block, properties: resp.properties } }
            }));
        }
        catch (e) {
            setSystemBlockDetails((prev) => ({
                ...prev,
                [blockId]: { loading: false, error: e.message }
            }));
        }
    }
    async function addChildBlock(type) {
        if (!selectedPageId)
            return;
        const props = {};
        if (type === "paragraph") {
            props.text = makeTextProp("");
        }
        else {
            props.language = makeTextProp("plaintext");
            props.code = makeTextProp("");
        }
        setPageChildrenError("");
        try {
            await nativeCall("workspace.createChildBlock", {
                parent_id: selectedPageId,
                type,
                props,
                insert_index: pageChildren.length
            });
            await reloadPageChildren();
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
    }
    async function moveChildBlock(blockId, newIndex) {
        if (!selectedPageId)
            return;
        setPageChildrenError("");
        try {
            await nativeCall("workspace.moveChildBlock", {
                parent_id: selectedPageId,
                block_id: blockId,
                new_index: newIndex
            });
            await reloadPageChildren();
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
    }
    async function deleteChildBlock(blockId) {
        setPageChildrenError("");
        try {
            await nativeCall("workspace.deleteBlock", { block_id: blockId, cascade: true });
            await reloadPageChildren();
        }
        catch (e) {
            setPageChildrenError(e.message);
        }
    }
    async function loadMoreEvents() {
        if (!selectedRunId || !runDetail?.events_next_cursor)
            return;
        setRunDetailLoading(true);
        setRunDetailError("");
        try {
            const resp = await nativeCall("workspace.getRunDetail", {
                run_id: selectedRunId,
                events_limit: 100,
                events_cursor: runDetail.events_next_cursor
            });
            setRunDetail((prev) => {
                if (!prev)
                    return resp;
                return {
                    ...prev,
                    events: [...prev.events, ...(resp.events ?? [])],
                    events_next_cursor: resp.events_next_cursor ?? null
                };
            });
        }
        catch (e) {
            setRunDetailError(e.message);
        }
        finally {
            setRunDetailLoading(false);
        }
    }
    async function loadEventPayload(eventId) {
        setSelectedEventId(eventId);
        setEventPayloadLoading(true);
        setEventPayloadError("");
        try {
            const resp = await nativeCall("workspace.getLogEventPayload", {
                event_id: eventId
            });
            setEventPayload(resp);
        }
        catch (e) {
            setEventPayload(null);
            setEventPayloadError(e.message);
        }
        finally {
            setEventPayloadLoading(false);
        }
    }
    return (_jsxs("div", { className: "app", children: [_jsxs("div", { className: "topbar", children: [_jsx("input", { value: url, onChange: (e) => setUrl(e.target.value), placeholder: "https://example.com" }), _jsx("button", { onClick: () => openUrl(url), children: "\u6253\u5F00 URL" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v1"), children: "Demo v1" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v2"), children: "Demo v2" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v1"), children: "Run Adapter v1" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v2"), children: "Run Adapter v2" }), _jsxs("button", { onClick: async () => {
                            const next = !safeOverride;
                            await nativeCall("setSafeModeOverride", { enabled: next });
                            setSafeOverride(next);
                        }, children: ["SAFE override: ", safeOverride ? "ON" : "OFF"] })] }), _jsx("div", { className: "tabs", children: tabs.map((t) => (_jsx("div", { className: `tab ${t === activeTab ? "active" : ""}`, onClick: () => setActiveTab(t), children: t }, t))) }), _jsxs("div", { className: "content", children: [_jsx("div", { className: "card", style: { marginBottom: 10 }, children: _jsxs("div", { children: ["Native: ", _jsx("span", { className: "mono", children: nativeStatus })] }) }), adapterRunJson ? (_jsxs("div", { className: "card", style: { marginBottom: 10 }, children: [_jsx("div", { children: "runAdapter result" }), _jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: adapterRunJson })] })) : null, rebuild ? (_jsxs("div", { className: "card", style: { marginBottom: 10 }, children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "REBUILD wizard" }), _jsx("input", { style: { flex: 1 }, value: rebuildFilter, onChange: (e) => setRebuildFilter(e.target.value), placeholder: "filter candidates" })] }), _jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["element: ", _jsx("span", { className: "mono", children: rebuild.element_name }), " \u00B7 reason:", " ", _jsx("span", { className: "mono", children: rebuild.reason })] }), reasonDetail ? (_jsxs("div", { className: "muted", style: { marginTop: 6, display: "flex", flexDirection: "column", gap: 4 }, children: [partsMismatched.length ? (_jsxs("div", { children: ["fingerprint mismatch:", " ", _jsx("span", { className: "mono", children: partsMismatched.join(", ") })] })) : null, partsMissing.length ? (_jsxs("div", { children: ["fingerprint parts missing:", " ", _jsx("span", { className: "mono", children: partsMissing.join(", ") })] })) : null, missingElements.length ? (_jsxs("div", { children: ["missing elements:", " ", _jsx("span", { className: "mono", children: missingElements.join(", ") })] })) : null, assertionsFailed.length ? (_jsxs("div", { children: ["assertions failed:", " ", _jsx("span", { className: "mono", children: assertionsFailed.join(", ") })] })) : null] })) : null, rebuildRecommendations.length ? (_jsxs("div", { style: { display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }, children: [_jsx("div", { className: "muted", children: "top recommendations" }), rebuildRecommendations.slice(0, 10).map((c, idx) => (_jsxs("button", { onClick: () => applyRebuildChoice(c), children: [c.role, " \u2014 ", c.name, " (score ", c.score_total?.toFixed?.(2) ?? c.score_total, ")"] }, `rec-${c.element_id ?? idx}`)))] })) : null, _jsx("div", { style: { display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }, children: rebuildCandidates
                                    .filter((c) => {
                                    const text = `${c.role ?? ""} ${c.name ?? ""}`.toLowerCase();
                                    return rebuildFilter ? text.includes(rebuildFilter.toLowerCase()) : true;
                                })
                                    .slice(0, 50)
                                    .map((c, idx) => (_jsxs("button", { onClick: () => applyRebuildChoice(c), children: [c.role, " \u2014 ", c.name] }, `${c.element_id ?? idx}`))) }), rebuildCandidates.length > 50 ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "showing first 50 candidates" })) : null] })) : null, tabContent] }), snapshotModalOpen ? (_jsx("div", { className: "modal-backdrop", children: _jsxs("div", { className: "modal", children: [_jsx("div", { className: "modal-title", children: "Freeze Snapshot" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Optional note to help identify this snapshot later." }), _jsx("textarea", { className: "modal-textarea", placeholder: "Note (optional)", value: snapshotNote, onChange: (e) => setSnapshotNote(e.target.value) }), _jsxs("div", { className: "modal-actions", children: [_jsx("button", { onClick: () => {
                                                        setSnapshotModalOpen(false);
                                                        setSnapshotNote("");
                                                    }, disabled: snapshotBusy, children: "Cancel" }), _jsx("button", { onClick: () => void createSnapshot(), disabled: snapshotBusy, children: snapshotBusy ? "Saving..." : "Save Snapshot" })] })] }) })) : null] }));
}
