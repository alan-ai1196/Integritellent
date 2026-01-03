import { jsx as _jsx, jsxs as _jsxs, Fragment as _Fragment } from "react/jsx-runtime";
import { useEffect, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";
const baseTabs = ["Home", "Workspace", "Timeline", "Templates", "Settings"];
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
function buildAboutText(info) {
    if (!info)
        return "";
    const migrations = info.migrations_applied?.map((row) => row.version).join(", ") ?? "";
    const paths = info.paths ?? {};
    const version = info.version || info.app_version || "";
    const lines = [
        `version: ${version}`,
        `app_version: ${info.app_version || ""}`,
        `commit: ${info.commit || ""}`,
        `build_timestamp_utc: ${info.build_timestamp_utc || ""}`,
        `build_config: ${info.build_config || ""}`,
        `cef_version: ${info.cef_version || ""}`,
        `db_schema_version: ${info.db_schema_version ?? ""}`,
        `migrations_applied: ${migrations || "-"}`,
        `appdata_root: ${info.appdata_root ?? ""}`,
        `ui_root: ${info.ui_root ?? ""}`,
        `templates_dir: ${info.templates_dir ?? ""}`,
        `portable_ui_leakage: ${info.portable_ui_leakage ? "true" : "false"}`,
        `workspace_root: ${paths.workspace_root ?? ""}`,
        `workspace_db: ${paths.workspace_db ?? ""}`,
        `logs_dir: ${paths.logs_dir ?? ""}`
    ];
    return lines.join("\n");
}
export function App() {
    const [activeTab, setActiveTab] = useState("Home");
    const [settingsSection, setSettingsSection] = useState("About");
    const [developerMode, setDeveloperMode] = useState(false);
    const [developerModeForced, setDeveloperModeForced] = useState(false);
    const [url, setUrl] = useState("https://example.com");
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
    const [workspaceSchemaId, setWorkspaceSchemaId] = useState("");
    const [workspaceSchemaName, setWorkspaceSchemaName] = useState("");
    const [reindexFromBeginning, setReindexFromBeginning] = useState(false);
    const [indexerStatus, setIndexerStatus] = useState(null);
    const [indexerStatusError, setIndexerStatusError] = useState("");
    const [selectedPageId, setSelectedPageId] = useState("");
    const [pageTitle, setPageTitle] = useState("");
    const [pageChildren, setPageChildren] = useState([]);
    const [pageChildrenLoading, setPageChildrenLoading] = useState(false);
    const [pageChildrenError, setPageChildrenError] = useState("");
    const [systemBlockExpanded, setSystemBlockExpanded] = useState({});
    const [systemBlockDetails, setSystemBlockDetails] = useState({});
    const [selectedRowId, setSelectedRowId] = useState("");
    const [runDetail, setRunDetail] = useState(null);
    const [runDetailLoading, setRunDetailLoading] = useState(false);
    const [runDetailError, setRunDetailError] = useState("");
    const [selectedEventId, setSelectedEventId] = useState("");
    const [eventPayload, setEventPayload] = useState(null);
    const [eventPayloadLoading, setEventPayloadLoading] = useState(false);
    const [eventPayloadError, setEventPayloadError] = useState("");
    const [buildInfo, setBuildInfo] = useState(null);
    const [buildInfoLoading, setBuildInfoLoading] = useState(false);
    const [buildInfoError, setBuildInfoError] = useState("");
    const [buildInfoCopied, setBuildInfoCopied] = useState("");
    const [supportIncludeDb, setSupportIncludeDb] = useState(false);
    const [supportIncludeFullActions, setSupportIncludeFullActions] = useState(false);
    const [supportIncludeSnapshots, setSupportIncludeSnapshots] = useState(false);
    const [supportRedactUrls, setSupportRedactUrls] = useState(true);
    const [supportExporting, setSupportExporting] = useState(false);
    const [supportError, setSupportError] = useState("");
    const [supportPath, setSupportPath] = useState("");
    const [supportDir, setSupportDir] = useState("");
    const [shareName, setShareName] = useState("Integritellent Template");
    const [shareDescription, setShareDescription] = useState("");
    const [shareOutDir, setShareOutDir] = useState("");
    const [shareExportDir, setShareExportDir] = useState("");
    const [shareZipPath, setShareZipPath] = useState("");
    const [shareReadmePath, setShareReadmePath] = useState("");
    const [shareShareCardPath, setShareShareCardPath] = useState("");
    const [shareCardText, setShareCardText] = useState("");
    const [shareExporting, setShareExporting] = useState(false);
    const [shareExportError, setShareExportError] = useState("");
    const [shareImporting, setShareImporting] = useState(false);
    const [shareImportError, setShareImportError] = useState("");
    const [shareImportBanner, setShareImportBanner] = useState("");
    const [templatesBuiltIn, setTemplatesBuiltIn] = useState([]);
    const [templatesUser, setTemplatesUser] = useState([]);
    const [templatesLoading, setTemplatesLoading] = useState(false);
    const [templatesError, setTemplatesError] = useState("");
    const [lastRestoreAt, setLastRestoreAt] = useState(null);
    const [lastRestoreId, setLastRestoreId] = useState("");
    const workspaceRootId = "page_home";
    const effectiveDeveloperMode = developerMode || developerModeForced;
    const tabs = baseTabs;
    const settingsTabs = effectiveDeveloperMode
        ? ["About", "Support", "Share", "Advanced", "Developer"]
        : ["About", "Support", "Share", "Advanced"];
    // Derived data for the REBUILD wizard panel (referenced by render helpers below).
    // Keep these above any closures/JSX that access them to avoid TS TDZ errors.
    const rebuild = adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
    const rebuildCandidates = rebuild?.candidates ?? [];
    const rebuildRecommendations = rebuild?.recommendations ?? [];
    const reasonDetail = rebuild?.reason_detail ?? null;
    const partsMismatched = reasonDetail?.parts_mismatched ?? [];
    const partsMissing = reasonDetail?.parts_missing ?? [];
    const missingElements = reasonDetail?.missing_elements ?? [];
    const assertionsFailed = reasonDetail?.assertions_failed ?? [];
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
        (async () => {
            try {
                const resp = await nativeCall("app.getUiSettings");
                const forced = Boolean(resp.dev_ui_forced);
                setDeveloperMode(Boolean(resp.developer_mode) || forced);
                setDeveloperModeForced(forced);
            }
            catch {
                setDeveloperMode(false);
                setDeveloperModeForced(false);
            }
        })();
    }, []);
    useEffect(() => {
        if (!effectiveDeveloperMode && settingsSection === "Developer") {
            setSettingsSection("About");
        }
    }, [effectiveDeveloperMode, settingsSection]);
    useEffect(() => {
        if (activeTab !== "Settings")
            return;
        if (settingsSection !== "Developer" || !effectiveDeveloperMode)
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
    }, [activeTab, settingsSection, logFilter, effectiveDeveloperMode]);
    useEffect(() => {
        if (activeTab !== "Settings")
            return;
        if (settingsSection !== "About")
            return;
        void refreshBuildInfo();
    }, [activeTab, settingsSection]);
    useEffect(() => {
        if (activeTab !== "Templates")
            return;
        void refreshTemplates();
    }, [activeTab]);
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
                const schemas = schemaResp.rows ?? [];
                setWorkspaceSchemas(schemas);
                let nextSchemaId = workspaceSchemaId;
                if (!nextSchemaId || !schemas.find((row) => row.schema_id === nextSchemaId)) {
                    const defaultSchema = schemas.find((row) => row.schema_id === "runs") ?? schemas[0];
                    nextSchemaId = defaultSchema?.schema_id ?? "";
                    setWorkspaceSchemaId(nextSchemaId);
                }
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
    }, [activeTab, workspaceSchemaId]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        if (!workspaceSchemaId)
            return;
        let alive = true;
        setWorkspaceLoading(true);
        setWorkspaceError("");
        (async () => {
            try {
                const schemaRow = workspaceSchemas.find((row) => row.schema_id === workspaceSchemaId);
                setWorkspaceSchemaName(schemaRow?.name ?? workspaceSchemaId);
                const parsedSchema = parseSchemaJson(schemaRow?.schema_json);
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
                    schema_id: workspaceSchemaId
                });
                if (!alive)
                    return;
                const views = viewsResp.rows ?? [];
                setWorkspaceViews(views);
                let nextView = views.find((row) => row.view_id === workspaceViewId) ??
                    views.find((row) => row.view_id.endsWith("_all")) ??
                    views[0];
                if (!nextView) {
                    throw new Error("views not found");
                }
                setWorkspaceViewId(nextView.view_id);
                setWorkspaceViewName(nextView.name ?? nextView.view_id);
                const resp = await nativeCall("workspace.queryView", {
                    view_id: nextView.view_id
                });
                if (!alive)
                    return;
                setWorkspaceColumns(resp.columns ?? []);
                setWorkspaceRows(resp.rows ?? []);
                setWorkspaceNextCursor(resp.next_cursor ?? null);
                setSelectedRowId("");
                setRunDetail(null);
                setSelectedEventId("");
                setEventPayload(null);
                setSelectedPageId("");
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
    }, [activeTab, workspaceSchemaId, workspaceSchemas, workspaceViewId]);
    useEffect(() => {
        if (activeTab !== "Home" && activeTab !== "Timeline")
            return;
        void refreshSnapshots();
    }, [activeTab]);
    useEffect(() => {
        if (activeTab !== "Home" && activeTab !== "Workspace")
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
        if (workspaceSchemaId !== "pages") {
            setPageChildren([]);
            setPageTitle("");
            setSelectedPageId("");
            return;
        }
        if (!selectedPageId) {
            setPageChildren([]);
            setPageTitle("");
            return;
        }
        let alive = true;
        setPageChildrenLoading(true);
        setPageChildrenError("");
        const currentRow = workspaceRows.find((row) => row.block_id === selectedPageId);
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
    }, [activeTab, workspaceSchemaId, selectedPageId, workspaceRows]);
    useEffect(() => {
        setSystemBlockExpanded({});
        setSystemBlockDetails({});
    }, [selectedPageId]);
    useEffect(() => {
        if (activeTab !== "Workspace")
            return;
        if (workspaceSchemaId !== "runs")
            return;
        if (!selectedRowId)
            return;
        let alive = true;
        setRunDetailLoading(true);
        setRunDetailError("");
        nativeCall("workspace.getRunDetail", {
            run_id: selectedRowId,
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
    }, [activeTab, workspaceSchemaId, selectedRowId]);
    const tabContent = (() => {
        switch (activeTab) {
            case "Home": {
                const pinnedSnapshots = snapshotRows.filter((row) => Boolean(row.values?._pinned));
                const lastSnapshotId = snapshotLastId;
                const lastSnapshotRow = lastSnapshotId
                    ? snapshotRows.find((row) => row.block_id === lastSnapshotId)
                    : null;
                const lastSnapshotTs = lastSnapshotRow ? formatTs(lastSnapshotRow.updated_at) : "";
                const lastRestoreLabel = lastRestoreAt ? formatTs(lastRestoreAt) : "-";
                const indexerState = indexerStatus?.state ?? (indexerStatusError ? "error" : "unknown");
                const indexerLastIndex = indexerStatus?.last_index_time ?? 0;
                const indexerOffset = indexerStatus?.last_offset ?? 0;
                const indexerError = indexerStatusError || indexerStatus?.last_error || "";
                return (_jsxs("div", { className: "home-grid", children: [shareImportBanner ? (_jsxs("div", { className: "info-banner", children: [_jsx("span", { children: shareImportBanner }), _jsx("button", { onClick: () => setShareImportBanner(""), children: "Dismiss" })] })) : null, _jsxs("div", { className: "card home-card", children: [_jsx("div", { className: "section-title", children: "Quick actions" }), _jsxs("div", { className: "home-actions", children: [_jsxs("label", { className: "field", children: [_jsx("span", { className: "muted", children: "Open URL" }), _jsxs("div", { className: "field-row", children: [_jsx("input", { value: url, onChange: (e) => setUrl(e.target.value), placeholder: "https://example.com" }), _jsx("button", { className: "button primary", onClick: () => openUrl(url), disabled: !url.trim(), children: "Open URL" })] })] }), _jsxs("div", { className: "home-buttons", children: [_jsx("button", { onClick: () => void importShareTemplate(), disabled: shareImporting, children: shareImporting ? "Importing..." : "Import Template" }), _jsx("button", { onClick: () => {
                                                        setSnapshotError("");
                                                        setSnapshotModalOpen(true);
                                                    }, disabled: snapshotBusy, children: snapshotBusy ? "Freezing..." : "Create Snapshot" }), _jsx("button", { onClick: () => void restoreSnapshot(snapshotLastId), disabled: !snapshotLastId || restoreBusy, children: restoreBusy ? "Restoring..." : "Restore Latest" })] }), snapshotError ? _jsx("div", { className: "muted", children: snapshotError }) : null, restoreError ? _jsx("div", { className: "muted", children: restoreError }) : null] })] }), _jsxs("div", { className: "card home-card", children: [_jsx("div", { className: "section-title", children: "Pinned snapshots" }), pinnedSnapshots.length ? (_jsx("div", { className: "mini-list", children: pinnedSnapshots.slice(0, 4).map((row) => (_jsxs("div", { className: "mini-row", children: [_jsx("span", { className: "mono", children: shortText(row.block_id, 18) }), _jsx("span", { className: "muted", children: formatTs(row.updated_at) || "-" }), _jsx("button", { onClick: () => void restoreSnapshot(row.block_id), children: "Restore" })] }, row.block_id))) })) : (_jsx("div", { className: "muted", children: "No pinned snapshots yet." })), _jsxs("div", { className: "home-meta", children: [_jsxs("div", { children: [_jsx("span", { className: "muted", children: "Last snapshot" }), _jsx("span", { className: "mono", children: snapshotLastId ? shortText(snapshotLastId, 18) : "-" })] }), _jsxs("div", { children: [_jsx("span", { className: "muted", children: "Last restore" }), _jsx("span", { className: "mono", children: lastRestoreId ? shortText(lastRestoreId, 18) : "-" })] })] }), _jsx("div", { className: "muted", children: lastSnapshotTs ? `Updated ${lastSnapshotTs}` : "No snapshots yet." }), lastRestoreAt ? (_jsxs("div", { className: "muted", children: ["Restored at ", lastRestoreLabel] })) : null] }), _jsxs("div", { className: "card home-card", children: [_jsx("div", { className: "section-title", children: "Indexer status" }), _jsxs("div", { className: "status-row", children: [_jsx("span", { className: `status-pill ${indexerState}`, children: indexerState }), _jsx("span", { className: "muted", children: "Last index" }), _jsx("span", { children: formatTs(indexerLastIndex) || "-" })] }), _jsxs("div", { className: "kv-grid indexer-grid", children: [_jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Last offset" }), _jsx("span", { children: indexerOffset })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Tracked snapshots" }), _jsx("span", { children: snapshotRows.length })] })] }), indexerError ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: indexerError })) : null] })] }));
            }
            case "Workspace": {
                const runProps = runDetail?.run?.properties ?? {};
                const runTitle = runDetail ? propString(runProps, "_title") || runDetail.run.block.id : "";
                const runStatus = runDetail ? propString(runProps, "_status") : "";
                const runOrigin = runDetail ? propString(runProps, "_origin") : "";
                const runUrl = runDetail ? propString(runProps, "_url") : "";
                const runStarted = runDetail ? propNumber(runProps, "_started_at") : null;
                const runEnded = runDetail ? propNumber(runProps, "_ended_at") : null;
                const rowColumns = workspaceColumns.length ? workspaceColumns : ["_title"];
                const rowGridStyle = {
                    gridTemplateColumns: `repeat(${rowColumns.length}, minmax(0, 1fr))`
                };
                const selectedRow = selectedRowId && workspaceRows.length
                    ? workspaceRows.find((row) => row.block_id === selectedRowId)
                    : null;
                return (_jsxs("div", { className: "workspace-shell", children: [_jsxs("div", { className: "card workspace-sidebar", children: [_jsx("div", { className: "section-title", children: "Schemas" }), workspaceError ? _jsx("div", { className: "muted", children: workspaceError }) : null, _jsxs("div", { className: "sidebar-list", children: [workspaceSchemas.map((schema) => (_jsxs("button", { className: `sidebar-item ${workspaceSchemaId === schema.schema_id ? "active" : ""}`, onClick: () => setWorkspaceSchemaId(schema.schema_id), children: [_jsx("div", { className: "sidebar-title", children: schema.name ?? schema.schema_id }), _jsx("div", { className: "muted", children: schema.schema_id })] }, schema.schema_id))), !workspaceSchemas.length && workspaceLoading ? (_jsx("div", { className: "muted", children: "loading..." })) : null] }), _jsx("div", { className: "divider" }), _jsx("div", { className: "section-title", children: "Views" }), _jsxs("div", { className: "sidebar-list", children: [workspaceViews.map((view) => (_jsxs("button", { className: `sidebar-item ${workspaceViewId === view.view_id ? "active" : ""}`, onClick: () => setWorkspaceViewId(view.view_id), children: [_jsx("div", { className: "sidebar-title", children: view.name ?? view.view_id }), _jsx("div", { className: "muted", children: view.view_type })] }, view.view_id))), !workspaceViews.length && workspaceLoading ? (_jsx("div", { className: "muted", children: "loading..." })) : null] })] }), _jsxs("div", { className: "workspace-main", children: [shareImportBanner ? (_jsxs("div", { className: "info-banner", children: [_jsx("span", { children: shareImportBanner }), _jsx("button", { onClick: () => setShareImportBanner(""), children: "Dismiss" })] })) : null, _jsxs("div", { className: "card workspace-table", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: workspaceSchemaName || "Workspace" }), _jsx("span", { className: "muted", children: workspaceViewName }), _jsx("div", { className: "spacer" }), workspaceSchemaId === "runs" ? (_jsxs(_Fragment, { children: [_jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: reindexFromBeginning, onChange: (e) => setReindexFromBeginning(e.target.checked) }), _jsx("span", { children: "from beginning" })] }), _jsx("button", { onClick: () => void requestReindex(), disabled: workspaceLoading, children: "Reindex logs" })] })) : null, _jsx("button", { onClick: () => void refreshWorkspaceView(), disabled: workspaceLoading, children: "Refresh" }), workspaceNextCursor ? (_jsx("button", { onClick: () => void loadMoreWorkspaceRows(), disabled: workspaceLoading, children: "Load more" })) : null] }), workspaceLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, workspaceError ? _jsx("div", { className: "muted", children: workspaceError }) : null, _jsxs("div", { className: "runs-table", children: [_jsx("div", { className: "runs-row runs-header", style: rowGridStyle, children: rowColumns.map((column) => (_jsx("div", { className: "cell", children: columnLabel(column) }, column))) }), workspaceRows.map((row) => (_jsx("div", { className: `runs-row ${selectedRowId === row.block_id ? "active" : ""}`, style: rowGridStyle, onClick: () => {
                                                        setSelectedRowId(row.block_id);
                                                        if (workspaceSchemaId === "pages") {
                                                            setSelectedPageId(row.block_id);
                                                        }
                                                        else {
                                                            setSelectedPageId("");
                                                        }
                                                    }, children: rowColumns.map((column) => {
                                                        const rawValue = row.values?.[column];
                                                        const value = column === "_title" && (rawValue === null || rawValue === undefined)
                                                            ? row.block_id
                                                            : rawValue;
                                                        return (_jsx("div", { className: "cell", children: formatViewValue(value, workspacePropTypes[column]) }, `${row.block_id}_${column}`));
                                                    }) }, row.block_id)))] }), !workspaceRows.length && !workspaceLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No rows yet." })) : null] }), _jsxs("div", { className: "card workspace-detail", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Detail" }), _jsx("div", { className: "spacer" }), selectedRowId ? (_jsx("span", { className: "mono", children: shortText(selectedRowId, 18) })) : null] }), !selectedRowId ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Select a row to view details." })) : null, selectedRowId && workspaceSchemaId === "runs" ? (_jsxs(_Fragment, { children: [runDetailLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, runDetailError ? _jsx("div", { className: "muted", children: runDetailError }) : null, runDetail ? (_jsxs(_Fragment, { children: [_jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Run" }), _jsxs("div", { className: "kv-grid", children: [_jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Title" }), _jsx("span", { children: runTitle || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Status" }), _jsx("span", { children: runStatus || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Origin" }), _jsx("span", { children: runOrigin || "-" })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "URL" }), _jsx("span", { children: shortText(runUrl || "-", 40) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Started" }), _jsx("span", { children: formatTs(runStarted) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Ended" }), _jsx("span", { children: formatTs(runEnded) })] }), _jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: "Updated" }), _jsx("span", { children: formatTs(runDetail.run.block.updated_at_ms) })] })] })] }), runDetail.rebuilds.length ? (_jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Rebuilds" }), _jsx("div", { className: "rebuild-list", children: runDetail.rebuilds.map((rebuild) => {
                                                                        const props = rebuild.properties ?? {};
                                                                        const title = propString(props, "_title") || rebuild.block.id;
                                                                        const status = propString(props, "_status");
                                                                        const reason = propString(props, "_reason");
                                                                        const patch = propString(props, "_patch_summary");
                                                                        return (_jsxs("div", { className: "rebuild-card", children: [_jsx("div", { className: "rebuild-title", children: shortText(title, 48) }), _jsxs("div", { className: "muted", children: ["status: ", status || "-"] }), reason ? (_jsxs("div", { className: "muted", children: ["reason: ", shortText(reason, 60)] })) : null, patch ? (_jsxs("div", { className: "muted", children: ["patch: ", shortText(patch, 60)] })) : null] }, rebuild.block.id));
                                                                    }) })] })) : null, _jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Events" }), _jsxs("div", { className: "events-table", children: [_jsxs("div", { className: "events-row events-header", children: [_jsx("div", { className: "cell", children: "Time" }), _jsx("div", { className: "cell", children: "Type" }), _jsx("div", { className: "cell", children: "Summary" })] }), runDetail.events.map((event) => (_jsxs("div", { className: `events-row ${selectedEventId === event.event_id ? "active" : ""}`, onClick: () => void loadEventPayload(event.event_id), children: [_jsx("div", { className: "cell", children: formatTs(event.ts_ms) }), _jsx("div", { className: "cell", children: event.event_type }), _jsx("div", { className: "cell", children: shortText(event.summary || event.event_type, 64) })] }, event.event_id)))] }), runDetail.events_next_cursor ? (_jsx("button", { style: { marginTop: 8 }, onClick: () => void loadMoreEvents(), disabled: runDetailLoading, children: "Load more events" })) : null] }), _jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Payload" }), eventPayloadLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, eventPayloadError ? (_jsx("div", { className: "muted", children: eventPayloadError })) : null, eventPayload ? (_jsx("pre", { className: "mono payload-box", children: JSON.stringify(eventPayload.payload, null, 2) })) : (_jsx("div", { className: "muted", children: "Select an event to load payload." }))] })] })) : null] })) : null, selectedRowId && workspaceSchemaId === "pages" ? (_jsx(_Fragment, { children: _jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Page editor" }), !selectedPageId ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Select a page to edit." })) : null, selectedPageId ? (_jsxs(_Fragment, { children: [_jsx("input", { className: "page-title-input", value: pageTitle, onChange: (e) => setPageTitle(e.target.value), onBlur: () => void savePageTitle(), placeholder: "Untitled" }), pageChildrenError ? (_jsx("div", { className: "muted", children: pageChildrenError })) : null, pageChildrenLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, _jsx("div", { className: "page-blocks", children: pageChildren.map((child, index) => {
                                                                    const props = child.properties ?? {};
                                                                    const isParagraph = child.block.type === "paragraph";
                                                                    const isCode = child.block.type === "code";
                                                                    const isSystem = !isParagraph && !isCode;
                                                                    const textValue = propString(props, "text");
                                                                    const codeValue = propString(props, "code");
                                                                    const langValue = propString(props, "language");
                                                                    const systemDetail = systemBlockDetails[child.block.id];
                                                                    const previewProps = systemDetail?.data?.properties ?? props;
                                                                    const previewEntries = isSystem
                                                                        ? buildPreviewEntries(previewProps)
                                                                        : [];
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
                                                                }) }), _jsxs("div", { className: "page-actions", children: [_jsx("button", { onClick: () => void addChildBlock("paragraph"), disabled: pageChildrenLoading, children: "Add paragraph" }), _jsx("button", { onClick: () => void addChildBlock("code"), disabled: pageChildrenLoading, children: "Add code" })] })] })) : null] }) })) : null, selectedRowId &&
                                            workspaceSchemaId !== "runs" &&
                                            workspaceSchemaId !== "pages" ? (_jsxs("div", { className: "detail-section", children: [_jsx("div", { className: "section-title", children: "Row detail" }), selectedRow?.values ? (_jsx("div", { className: "kv-grid", children: Object.entries(selectedRow.values).map(([key, value]) => (_jsxs("div", { className: "kv", children: [_jsx("span", { className: "muted", children: columnLabel(key) }), _jsx("span", { children: formatViewValue(value, workspacePropTypes[key]) })] }, key))) })) : (_jsx("div", { className: "muted", children: "No detail values available." }))] })) : null] })] })] }));
            }
            case "Timeline":
                return (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Snapshot timeline" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => {
                                        setSnapshotError("");
                                        setSnapshotModalOpen(true);
                                    }, disabled: snapshotBusy, children: snapshotBusy ? "Freezing..." : "Freeze now" }), _jsx("button", { onClick: () => void restoreSnapshot(snapshotLastId), disabled: !snapshotLastId || restoreBusy, children: restoreBusy ? "Restoring..." : "Restore Latest" }), _jsx("button", { onClick: () => void refreshSnapshots(), disabled: snapshotLoading, children: "Refresh" })] }), snapshotLastId ? (_jsxs("div", { className: "muted", children: ["Last snapshot: ", _jsx("span", { className: "mono", children: shortText(snapshotLastId, 18) })] })) : (_jsx("div", { className: "muted", children: "Capture layout + url + scroll for the WebPanel." })), snapshotError ? _jsx("div", { className: "muted", children: snapshotError }) : null, restoreError ? _jsx("div", { className: "muted", children: restoreError }) : null, restoreResult ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: [_jsxs("div", { children: ["Restore: ", restoreResult.overall_ok ? "ok" : "check failures"] }), restoreResult.results?.map((item) => (_jsxs("div", { children: [shortText(item.url || item.block_id, 48), " \u00B7 nav", " ", item.navigated_ok ? "ok" : "fail", " \u00B7 wait", " ", item.wait_ok ? "ok" : "fail", " \u00B7 scroll", " ", item.scrolled_ok ? "ok" : "fail"] }, `${item.block_id}_${item.url}`)))] })) : null, snapshotLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, snapshotListError ? _jsx("div", { className: "muted", children: snapshotListError }) : null, _jsxs("div", { className: "snapshots-table", children: [_jsxs("div", { className: "snapshots-row snapshots-header", children: [_jsx("div", { className: "cell", children: "Created" }), _jsx("div", { className: "cell", children: "Kind" }), _jsx("div", { className: "cell", children: "Reason" }), _jsx("div", { className: "cell", children: "Note" }), _jsx("div", { className: "cell", children: "Pinned" }), _jsx("div", { className: "cell", children: "Actions" })] }), snapshotRows.map((row) => {
                                    const values = row.values ?? {};
                                    const pinned = Boolean(values._pinned);
                                    return (_jsxs("div", { className: "snapshots-row", children: [_jsx("div", { className: "cell", children: formatTs(row.updated_at) || "-" }), _jsx("div", { className: "cell", children: values._kind ?? "-" }), _jsx("div", { className: "cell", children: values._reason ?? "-" }), _jsx("div", { className: "cell", children: values._note ? shortText(values._note, 40) : "-" }), _jsx("div", { className: "cell", children: pinned ? "yes" : "-" }), _jsxs("div", { className: "cell", children: [_jsx("button", { onClick: () => void restoreSnapshot(row.block_id), children: "Restore" }), _jsx("button", { onClick: () => void pinSnapshot(row.block_id, !pinned), children: pinned ? "Unpin" : "Pin" }), _jsx("button", { onClick: () => void deleteSnapshot(row.block_id, pinned), children: "Delete" })] })] }, row.block_id));
                                }), !snapshotRows.length && !snapshotLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No snapshots yet." })) : null] })] }));
            case "Templates":
                return (_jsxs("div", { className: "templates-shell", children: [_jsxs("div", { className: "card templates-actions", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Templates" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => {
                                                setActiveTab("Settings");
                                                setSettingsSection("Share");
                                            }, children: "Export Template (Safe)" }), _jsx("button", { onClick: () => void importShareTemplate(), disabled: shareImporting, children: shareImporting ? "Importing..." : "Import Template" }), _jsx("button", { onClick: () => void refreshTemplates(), disabled: templatesLoading, children: "Refresh" })] }), templatesError ? _jsx("div", { className: "muted", children: templatesError }) : null, templatesLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null] }), _jsxs("div", { className: "templates-grid", children: [_jsxs("div", { className: "card", children: [_jsx("div", { className: "section-title", children: "Built-in templates" }), templatesBuiltIn.length ? (_jsx("div", { className: "template-list", children: templatesBuiltIn.map((entry) => (_jsxs("div", { className: "template-card", children: [_jsx("div", { className: "template-title", children: entry.name }), _jsx("div", { className: "muted", children: entry.description || "No description provided." }), _jsxs("div", { className: "template-meta", children: ["Entry page:", " ", _jsx("span", { className: "mono", children: entry.entry_page_id ? shortText(entry.entry_page_id, 18) : "-" })] }), _jsxs("div", { className: "template-actions", children: [_jsx("button", { onClick: () => void importTemplateFromList(entry.zip_path), children: "Import" }), entry.folder_path ? (_jsx("button", { onClick: async () => {
                                                                    try {
                                                                        await openPath(entry.folder_path || entry.zip_path);
                                                                    }
                                                                    catch (e) {
                                                                        setTemplatesError(e.message);
                                                                    }
                                                                }, children: "Open folder" })) : null] })] }, entry.id))) })) : (_jsx("div", { className: "muted", children: "No built-in templates found." }))] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "section-title", children: "Your templates" }), templatesUser.length ? (_jsx("div", { className: "template-list", children: templatesUser.map((entry) => (_jsxs("div", { className: "template-card", children: [_jsx("div", { className: "template-title", children: entry.name }), _jsx("div", { className: "muted", children: entry.description || "No description provided." }), _jsxs("div", { className: "template-meta", children: ["Entry page:", " ", _jsx("span", { className: "mono", children: entry.entry_page_id ? shortText(entry.entry_page_id, 18) : "-" })] }), _jsxs("div", { className: "template-actions", children: [_jsx("button", { onClick: () => void importTemplateFromList(entry.zip_path), children: "Import" }), entry.folder_path ? (_jsx("button", { onClick: async () => {
                                                                    try {
                                                                        await openPath(entry.folder_path || entry.zip_path);
                                                                    }
                                                                    catch (e) {
                                                                        setTemplatesError(e.message);
                                                                    }
                                                                }, children: "Open folder" })) : null] })] }, entry.id))) })) : (_jsx("div", { className: "muted", children: "No user templates yet." }))] })] })] }));
            case "Settings": {
                const info = buildInfo;
                const migrations = info?.migrations_applied?.map((row) => row.version) ?? [];
                const migrationText = migrations.length ? migrations.join(", ") : "-";
                const versionLabel = info?.version || info?.app_version || "-";
                const aboutRows = [
                    { label: "Version", value: versionLabel },
                    { label: "App version", value: info?.app_version },
                    { label: "Commit", value: info?.commit },
                    { label: "Build timestamp", value: info?.build_timestamp_utc },
                    { label: "Build config", value: info?.build_config },
                    { label: "CEF version", value: info?.cef_version },
                    {
                        label: "DB schema version",
                        value: info?.db_schema_version !== undefined ? String(info.db_schema_version) : ""
                    },
                    { label: "Migrations applied", value: migrationText },
                    { label: "App data root", value: info?.appdata_root },
                    { label: "UI root", value: info?.ui_root },
                    { label: "Templates dir", value: info?.templates_dir },
                    { label: "Workspace root", value: info?.paths?.workspace_root },
                    { label: "Workspace DB", value: info?.paths?.workspace_db },
                    { label: "Logs dir", value: info?.paths?.logs_dir },
                    { label: "Native status", value: nativeStatus }
                ];
                return (_jsxs("div", { className: "settings-shell", children: [_jsxs("div", { className: "card settings-nav", children: [_jsx("div", { className: "section-title", children: "Settings" }), settingsTabs.map((section) => (_jsx("button", { className: `settings-link ${settingsSection === section ? "active" : ""}`, onClick: () => setSettingsSection(section), children: section }, section)))] }), _jsxs("div", { className: "settings-content", children: [settingsSection === "About" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "About" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void refreshBuildInfo(), disabled: buildInfoLoading, children: "Refresh" })] }), buildInfoError ? _jsx("div", { className: "muted", children: buildInfoError }) : null, buildInfoLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, info?.portable_ui_leakage ? (_jsxs("div", { className: "warning-banner", children: [_jsx("div", { className: "warning-title", children: "Portable UI leakage detected" }), _jsx("div", { children: "This portable build resolved the UI from a repo/dev path. Packaging should fail if this persists." })] })) : null, info ? (_jsx("div", { className: "about-table", children: aboutRows.map((row) => (_jsxs("div", { className: "about-row", children: [_jsx("span", { className: "muted", children: row.label }), _jsx("span", { className: "mono about-value", children: row.value || "-" })] }, row.label))) })) : null, _jsxs("div", { className: "about-actions", children: [_jsx("button", { onClick: () => void copyBuildInfo(), disabled: !info, children: "Copy Info" }), buildInfoCopied ? _jsx("span", { className: "muted", children: buildInfoCopied }) : null] })] })) : null, settingsSection === "Support" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Support" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void exportSupportBundle(), disabled: supportExporting, children: supportExporting ? "Exporting..." : "Export Support Bundle" })] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Safe by default. The database is excluded unless you opt in." }), _jsxs("div", { className: "support-options", children: [_jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeDb, onChange: (e) => setSupportIncludeDb(e.target.checked) }), _jsx("span", { children: "Include DB (may contain notes)" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeFullActions, onChange: (e) => setSupportIncludeFullActions(e.target.checked) }), _jsx("span", { children: "Include full actions.jsonl" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeSnapshots, onChange: (e) => setSupportIncludeSnapshots(e.target.checked) }), _jsx("span", { children: "Include snapshots" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportRedactUrls, onChange: (e) => setSupportRedactUrls(e.target.checked) }), _jsx("span", { children: "Redact URLs" })] })] }), supportError ? _jsx("div", { className: "muted", children: supportError }) : null, supportPath ? (_jsxs("div", { className: "support-result", children: [_jsx("span", { className: "mono support-path", children: supportPath }), _jsx("button", { onClick: () => void openSupportFolder(), children: "Open Folder" })] })) : null] })) : null, settingsSection === "Share" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Share" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void exportShareTemplate(), disabled: shareExporting, children: shareExporting ? "Exporting..." : "Export Template (Safe)" })] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Safe template export. URLs are sanitized. Runs, logs, snapshots, and sessions are excluded." }), _jsxs("div", { className: "share-form", children: [_jsxs("label", { className: "share-field", children: [_jsx("span", { className: "muted", children: "Template name" }), _jsx("input", { className: "share-input", value: shareName, onChange: (e) => setShareName(e.target.value), placeholder: "Template name" })] }), _jsxs("label", { className: "share-field", children: [_jsx("span", { className: "muted", children: "Description (optional)" }), _jsx("textarea", { className: "share-textarea", value: shareDescription, onChange: (e) => setShareDescription(e.target.value), placeholder: "Short description", rows: 3 })] })] }), _jsxs("div", { className: "share-actions", children: [_jsx("button", { onClick: () => void pickShareFolder(), children: "Choose Folder" }), shareOutDir ? (_jsx("span", { className: "mono share-path", children: shareOutDir })) : (_jsx("span", { className: "muted", children: "Using default output folder." }))] }), shareExportError ? _jsx("div", { className: "muted", children: shareExportError }) : null, shareZipPath ? (_jsxs("div", { className: "share-result", children: [_jsx("span", { className: "mono share-path", children: shareZipPath }), _jsx("button", { onClick: () => void openShareFolder(), children: "Open Folder" }), _jsx("button", { onClick: () => void copyShareMessage(), disabled: !shareCardText, children: "Copy Share Message" })] })) : null, _jsx("div", { className: "share-divider" }), _jsxs("div", { className: "share-import", children: [_jsx("div", { className: "share-section-title", children: "Import Template" }), _jsx("button", { onClick: () => void importShareTemplate(), disabled: shareImporting, children: shareImporting ? "Importing..." : "Import Template..." }), shareImportError ? _jsx("div", { className: "muted", children: shareImportError }) : null] })] })) : null, settingsSection === "Advanced" ? (_jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "Advanced" }) }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Enable developer tools and diagnostics panels." }), _jsxs("label", { className: "checkbox", style: { marginTop: 12 }, children: [_jsx("input", { type: "checkbox", checked: effectiveDeveloperMode, onChange: (e) => void updateDeveloperMode(e.target.checked), disabled: developerModeForced }), _jsx("span", { children: "Developer Mode" })] }), developerModeForced ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["Forced via ", _jsx("span", { className: "mono", children: "--dev-ui" }), "."] })) : null] })) : null, settingsSection === "Developer" && effectiveDeveloperMode ? (_jsxs("div", { className: "settings-stack", children: [_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Developer controls" }), _jsx("div", { className: "spacer" }), developerModeForced ? (_jsx("span", { className: "muted", children: "--dev-ui" })) : null] }), _jsxs("div", { className: "dev-actions", children: [_jsxs("label", { className: "field", children: [_jsx("span", { className: "muted", children: "Open URL" }), _jsxs("div", { className: "field-row", children: [_jsx("input", { value: url, onChange: (e) => setUrl(e.target.value), placeholder: "https://example.com" }), _jsx("button", { onClick: () => openUrl(url), disabled: !url.trim(), children: "Open URL" })] })] }), _jsxs("div", { className: "dev-buttons", children: [_jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v1"), children: "Demo v1" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v2"), children: "Demo v2" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v1"), children: "Run Adapter v1" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v2"), children: "Run Adapter v2" }), _jsxs("button", { onClick: async () => {
                                                                        const next = !safeOverride;
                                                                        await nativeCall("setSafeModeOverride", { enabled: next });
                                                                        setSafeOverride(next);
                                                                    }, children: ["SAFE override: ", safeOverride ? "ON" : "OFF"] })] })] })] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "Adapter run" }) }), adapterRunJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: adapterRunJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Run an adapter to see output." }))] }), rebuild ? (_jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "REBUILD wizard" }), _jsx("input", { style: { flex: 1 }, value: rebuildFilter, onChange: (e) => setRebuildFilter(e.target.value), placeholder: "filter candidates" })] }), _jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["element: ", _jsx("span", { className: "mono", children: rebuild.element_name }), " \u00B7 reason:", " ", _jsx("span", { className: "mono", children: rebuild.reason })] }), reasonDetail ? (_jsxs("div", { className: "muted", style: {
                                                        marginTop: 6,
                                                        display: "flex",
                                                        flexDirection: "column",
                                                        gap: 4
                                                    }, children: [partsMismatched.length ? (_jsxs("div", { children: ["fingerprint mismatch:", " ", _jsx("span", { className: "mono", children: partsMismatched.join(", ") })] })) : null, partsMissing.length ? (_jsxs("div", { children: ["fingerprint parts missing:", " ", _jsx("span", { className: "mono", children: partsMissing.join(", ") })] })) : null, missingElements.length ? (_jsxs("div", { children: ["missing elements:", " ", _jsx("span", { className: "mono", children: missingElements.join(", ") })] })) : null, assertionsFailed.length ? (_jsxs("div", { children: ["assertions failed:", " ", _jsx("span", { className: "mono", children: assertionsFailed.join(", ") })] })) : null] })) : null, rebuildRecommendations.length ? (_jsxs("div", { style: {
                                                        display: "flex",
                                                        flexDirection: "column",
                                                        gap: 6,
                                                        marginTop: 10
                                                    }, children: [_jsx("div", { className: "muted", children: "top recommendations" }), rebuildRecommendations.slice(0, 10).map((c, idx) => (_jsxs("button", { onClick: () => applyRebuildChoice(c), children: [c.role, " - ", c.name, " (score", " ", c.score_total?.toFixed?.(2) ?? c.score_total, ")"] }, `rec-${c.element_id ?? idx}`)))] })) : null, _jsx("div", { style: {
                                                        display: "flex",
                                                        flexDirection: "column",
                                                        gap: 6,
                                                        marginTop: 10
                                                    }, children: rebuildCandidates
                                                        .filter((c) => {
                                                        const text = `${c.role ?? ""} ${c.name ?? ""}`.toLowerCase();
                                                        return rebuildFilter ? text.includes(rebuildFilter.toLowerCase()) : true;
                                                    })
                                                        .slice(0, 50)
                                                        .map((c, idx) => (_jsxs("button", { onClick: () => applyRebuildChoice(c), children: [c.role, " - ", c.name] }, `${c.element_id ?? idx}`))) }), rebuildCandidates.length > 50 ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "showing first 50 candidates" })) : null] })) : null, _jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "ActionLog tail" }), _jsx("input", { style: { flex: 1 }, value: logFilter, onChange: (e) => setLogFilter(e.target.value), placeholder: "filter substring (optional)" })] }), logsJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: logsJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "waiting..." }))] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "WebPanel snapshot" }) }), _jsxs("div", { style: { display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }, children: [_jsx("button", { onClick: async () => {
                                                                const r = await nativeCall("getSnapshot");
                                                                setSnapshotJson(JSON.stringify(r, null, 2));
                                                            }, children: "getSnapshot" }), _jsx("button", { onClick: async () => {
                                                                const r = await nativeCall("listInteractables");
                                                                setInteractablesJson(JSON.stringify(r, null, 2));
                                                            }, children: "listInteractables" })] }), snapshotJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: snapshotJson })) : null, interactablesJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: interactablesJson })) : null] })] })) : null] })] }));
            }
            default:
                return null;
        }
    })();
    async function refreshBuildInfo() {
        setBuildInfoLoading(true);
        setBuildInfoError("");
        try {
            const resp = await nativeCall("app.getBuildInfo");
            setBuildInfo(resp);
        }
        catch (e) {
            setBuildInfoError(e.message);
        }
        finally {
            setBuildInfoLoading(false);
        }
    }
    async function copyBuildInfo() {
        const text = buildAboutText(buildInfo);
        if (!text)
            return;
        try {
            await navigator.clipboard.writeText(text);
            setBuildInfoCopied("Copied.");
        }
        catch {
            setBuildInfoCopied("Copy failed.");
        }
        window.setTimeout(() => setBuildInfoCopied(""), 1500);
    }
    async function exportSupportBundle() {
        setSupportExporting(true);
        setSupportError("");
        try {
            const resp = await nativeCall("diagnostics.exportSupportBundle", {
                include_db: supportIncludeDb,
                include_full_actions: supportIncludeFullActions,
                include_snapshots: supportIncludeSnapshots,
                redact_urls: supportRedactUrls
            });
            setSupportPath(resp.path ?? "");
            setSupportDir(resp.dir ?? "");
        }
        catch (e) {
            setSupportError(e.message);
        }
        finally {
            setSupportExporting(false);
        }
    }
    async function openSupportFolder() {
        const target = supportDir || supportPath;
        if (!target)
            return;
        const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
        const folder = supportDir || (lastSlash > 0 ? target.slice(0, lastSlash) : target);
        try {
            await openPath(folder);
        }
        catch (e) {
            setSupportError(e.message);
        }
    }
    async function pickShareFolder() {
        setShareExportError("");
        try {
            const resp = await nativeCall("shell.pickFolder", {
                title: "Select Template Export Folder"
            });
            if (resp.canceled || !resp.path)
                return;
            setShareOutDir(resp.path);
        }
        catch (e) {
            setShareExportError(e.message);
        }
    }
    async function exportShareTemplate() {
        setShareExporting(true);
        setShareExportError("");
        try {
            const params = {
                name: shareName,
                description: shareDescription
            };
            if (shareOutDir) {
                params.out_dir = shareOutDir;
            }
            const resp = await nativeCall("share.exportTemplateSafe", params);
            setShareExportDir(resp.output_dir ?? "");
            setShareZipPath(resp.zip_path ?? "");
            setShareReadmePath(resp.readme_path ?? "");
            setShareShareCardPath(resp.share_card_path ?? "");
            setShareCardText(resp.share_card_text ?? "");
        }
        catch (e) {
            setShareExportError(e.message);
        }
        finally {
            setShareExporting(false);
        }
    }
    async function openShareFolder() {
        const target = shareExportDir || shareOutDir || shareZipPath;
        if (!target)
            return;
        const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
        const folder = lastSlash > 0 ? target.slice(0, lastSlash) : target;
        try {
            await openPath(folder);
        }
        catch (e) {
            setShareExportError(e.message);
        }
    }
    async function copyShareMessage() {
        if (!shareCardText)
            return;
        try {
            await navigator.clipboard.writeText(shareCardText);
        }
        catch {
        }
    }
    async function importShareTemplate() {
        setShareImporting(true);
        setShareImportError("");
        try {
            const pick = await nativeCall("shell.pickFile", {
                title: "Select Template Zip",
                filter_name: "Integritellent Template",
                filter_pattern: "*.integritellent-template.zip"
            });
            if (pick.canceled || !pick.path) {
                return;
            }
            await importTemplateZip(pick.path);
        }
        catch (e) {
            setShareImportError(e.message);
        }
        finally {
            setShareImporting(false);
        }
    }
    async function importTemplateZip(zipPath) {
        const resp = await nativeCall("share.importTemplateSafe", {
            zip_path: zipPath
        });
        const entry = resp.entry_page_id ?? resp.opened_entry_page_id ?? "";
        setShareImportBanner("Imported template. No account/session data included. URLs are sanitized.");
        setActiveTab("Workspace");
        setWorkspaceSchemaId("pages");
        setWorkspaceViewId("");
        setSelectedRowId(entry);
        setSelectedEventId("");
        setRunDetail(null);
        setEventPayload(null);
        setSelectedPageId(entry);
    }
    async function importTemplateFromList(zipPath) {
        setTemplatesError("");
        try {
            await importTemplateZip(zipPath);
        }
        catch (e) {
            setTemplatesError(e.message);
        }
    }
    async function openPath(target) {
        if (!target)
            return;
        await nativeCall("filesystem.openPath", { path: target });
    }
    async function updateDeveloperMode(nextEnabled) {
        const prev = developerMode;
        setDeveloperMode(nextEnabled);
        try {
            await nativeCall("app.setUiSettings", { developer_mode: nextEnabled });
        }
        catch {
            setDeveloperMode(prev);
        }
    }
    async function refreshTemplates() {
        setTemplatesLoading(true);
        setTemplatesError("");
        try {
            const resp = await nativeCall("templates.list");
            setTemplatesBuiltIn(resp.built_in ?? []);
            setTemplatesUser(resp.user ?? []);
        }
        catch (e) {
            setTemplatesError(e.message);
        }
        finally {
            setTemplatesLoading(false);
        }
    }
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
            setLastRestoreAt(Date.now());
            setLastRestoreId(snapshotId);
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
            const rows = resp.rows ?? [];
            setSnapshotRows(rows);
            let latestId = "";
            let latestTs = 0;
            for (const row of rows) {
                if (row.updated_at > latestTs) {
                    latestTs = row.updated_at;
                    latestId = row.block_id;
                }
            }
            setSnapshotLastId(latestId);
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
    async function refreshWorkspaceView(viewId) {
        const targetViewId = viewId || workspaceViewId;
        if (!targetViewId)
            return;
        setWorkspaceLoading(true);
        setWorkspaceError("");
        try {
            const resp = await nativeCall("workspace.queryView", {
                view_id: targetViewId
            });
            setWorkspaceColumns(resp.columns ?? []);
            setWorkspaceRows(resp.rows ?? []);
            setWorkspaceNextCursor(resp.next_cursor ?? null);
            setSelectedRowId("");
            setSelectedPageId("");
            setRunDetail(null);
        }
        catch (e) {
            setWorkspaceError(e.message);
        }
        finally {
            setWorkspaceLoading(false);
        }
    }
    async function loadMoreWorkspaceRows() {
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
            setWorkspaceRows((prev) => prev.map((row) => row.block_id === selectedPageId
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
        if (!selectedRowId || !runDetail?.events_next_cursor)
            return;
        setRunDetailLoading(true);
        setRunDetailError("");
        try {
            const resp = await nativeCall("workspace.getRunDetail", {
                run_id: selectedRowId,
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
    return (_jsxs("div", { className: "app", children: [_jsxs("div", { className: "app-header", children: [_jsxs("div", { className: "brand", children: [_jsx("div", { className: "brand-title", children: "Integritellent" }), _jsx("div", { className: "brand-subtitle", children: "Public v0" })] }), _jsx("div", { className: "main-nav", children: tabs.map((t) => (_jsx("button", { className: `nav-button ${t === activeTab ? "active" : ""}`, onClick: () => setActiveTab(t), children: t }, t))) }), _jsx("div", { className: "header-meta", children: effectiveDeveloperMode ? _jsx("span", { className: "dev-pill", children: "Developer" }) : null })] }), _jsx("div", { className: "content", children: tabContent }), snapshotModalOpen ? (_jsx("div", { className: "modal-backdrop", children: _jsxs("div", { className: "modal", children: [_jsx("div", { className: "modal-title", children: "Freeze Snapshot" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Optional note to help identify this snapshot later." }), _jsx("textarea", { className: "modal-textarea", placeholder: "Note (optional)", value: snapshotNote, onChange: (e) => setSnapshotNote(e.target.value) }), _jsxs("div", { className: "modal-actions", children: [_jsx("button", { onClick: () => {
                                        setSnapshotModalOpen(false);
                                        setSnapshotNote("");
                                    }, disabled: snapshotBusy, children: "Cancel" }), _jsx("button", { onClick: () => void createSnapshot(), disabled: snapshotBusy, children: snapshotBusy ? "Saving..." : "Save Snapshot" })] })] }) })) : null] }));
}
