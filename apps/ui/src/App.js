import { jsx as _jsx, jsxs as _jsxs, Fragment as _Fragment } from "react/jsx-runtime";
import React, { useEffect, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";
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
function templateIncludesLabel(entry) {
    const included = entry.included;
    if (!included)
        return "none";
    const labels = [];
    if (included.urls)
        labels.push("URLs");
    if (included.scroll)
        labels.push("scroll");
    if (included.screenshot)
        labels.push("screenshots");
    if (included.mhtml)
        labels.push("MHTML");
    return labels.length ? labels.join(", ") : "none";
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
    const [activeSection, setActiveSection] = useState("Workbench");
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
    const [freezeOp, setFreezeOp] = useState(null);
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
    const [reindexBusy, setReindexBusy] = useState(false);
    const [reindexOp, setReindexOp] = useState(null);
    const [reindexTimedOut, setReindexTimedOut] = useState(false);
    const [reindexLastOpId, setReindexLastOpId] = useState("");
    const reindexRunRef = React.useRef(0);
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
    const [shareIncludeUrls, setShareIncludeUrls] = useState(false);
    const [shareIncludeScroll, setShareIncludeScroll] = useState(false);
    const [shareIncludeScreenshot, setShareIncludeScreenshot] = useState(false);
    const [shareIncludeMhtml, setShareIncludeMhtml] = useState(false);
    const [shareSensitivePromptAck, setShareSensitivePromptAck] = useState(false);
    const [shareSensitivePromptOpen, setShareSensitivePromptOpen] = useState(false);
    const [shareSensitivePromptDontAsk, setShareSensitivePromptDontAsk] = useState(false);
    const [sharePendingToggle, setSharePendingToggle] = useState(null);
    const [templatesBuiltIn, setTemplatesBuiltIn] = useState([]);
    const [templatesUser, setTemplatesUser] = useState([]);
    const [templatesLoading, setTemplatesLoading] = useState(false);
    const [templatesError, setTemplatesError] = useState("");
    const [lastRestoreAt, setLastRestoreAt] = useState(null);
    const [lastRestoreId, setLastRestoreId] = useState("");
    const [workbenchLoading, setWorkbenchLoading] = useState(false);
    const [workbenchError, setWorkbenchError] = useState("");
    const [workspaces, setWorkspaces] = useState([]);
    const [activeWorkspaceId, setActiveWorkspaceId] = useState("");
    const [workbenchTabs, setWorkbenchTabs] = useState([]);
    const [workbenchPanes, setWorkbenchPanes] = useState([]);
    const [activeTabId, setActiveTabId] = useState("");
    const [addressValue, setAddressValue] = useState("");
    // Address bar draft/committed separation: when editing, addressValue is the draft;
    // committedValue tracks the last known url from activeTab/liveState.
    // While addressBarEditing is true, poll/refresh won't overwrite addressValue.
    const [addressBarEditing, setAddressBarEditing] = useState(false);
    const addressBarEditingRef = React.useRef(false);
    const [workspaceSearch, setWorkspaceSearch] = useState("");
    const [workspaceActionError, setWorkspaceActionError] = useState("");
    const [workspaceCreating, setWorkspaceCreating] = useState(false);
    const [draggingTabId, setDraggingTabId] = useState(null);
    const [tabDropTargetId, setTabDropTargetId] = useState(null);
    const [sidebarSectionsOpen, setSidebarSectionsOpen] = useState({
        workbench: true,
        tabs: true,
        timeline: true,
        templates: true
    });
    const [liveState, setLiveState] = useState({
        attached: false,
        pane_id: null,
        tab_id: null,
        url: "",
        title: "",
        can_back: false,
        can_forward: false,
        loading: false,
        attached_count: 0,
        attach_generation: 0
    });
    const [liveError, setLiveError] = useState("");
    const [offlineCacheState, setOfflineCacheState] = useState(null);
    const [offlineCacheMaxMb, setOfflineCacheMaxMb] = useState(50);
    const [offlineCacheMaxMbDraft, setOfflineCacheMaxMbDraft] = useState("50");
    const [panePreviewModes, setPanePreviewModes] = useState({});
    const workspaceRootId = "page_home";
    const effectiveDeveloperMode = developerMode || developerModeForced;
    const settingsTabs = [
        "About",
        "Support",
        "Share Defaults",
        "Privacy",
        "Developer"
    ];
    const settingsLabels = {
        About: "About",
        Support: "Support Bundle",
        "Share Defaults": "Share Defaults",
        Privacy: "Privacy",
        Developer: "Developer"
    };
    const activeWorkspace = workspaces.find((workspace) => workspace.workspace_id === activeWorkspaceId);
    const sortedWorkbenchTabs = [...workbenchTabs].sort((a, b) => a.position - b.position);
    const sortedWorkbenchPanes = [...workbenchPanes].sort((a, b) => a.z_index - b.z_index);
    const workspaceQuery = workspaceSearch.trim().toLowerCase();
    const filteredWorkspaces = [...workspaces]
        .filter((workspace) => {
        if (!workspaceQuery)
            return true;
        return workspace.name.toLowerCase().includes(workspaceQuery);
    })
        .sort((a, b) => b.last_opened_at_ms - a.last_opened_at_ms);
    const activeTabPanes = workbenchPanes.filter((pane) => pane.tab_id === activeTabId);
    const activePaneForLive = activeTabPanes.find((pane) => pane.is_focused) ?? activeTabPanes[0] ?? null;
    const liveAttachedToActive = liveState.attached && liveState.tab_id === activeTabId;
    const activePanePreviewMode = activePaneForLive
        ? panePreviewModes[activePaneForLive.pane_id]
        : undefined;
    const activePaneIsOfflinePreview = Boolean(activePanePreviewMode === "offline") && !liveAttachedToActive;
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
    const canvasRef = React.useRef(null);
    const panesRef = React.useRef([]);
    const dragStateRef = React.useRef(null);
    const offlineCacheRunRef = React.useRef(0);
    const liveScrollRestoreRef = React.useRef({});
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
                if (typeof resp.offline_cache_max_mhtml_mb === "number") {
                    setOfflineCacheMaxMb(resp.offline_cache_max_mhtml_mb);
                    setOfflineCacheMaxMbDraft(String(resp.offline_cache_max_mhtml_mb));
                }
                if (resp.share_defaults) {
                    setShareIncludeUrls(Boolean(resp.share_defaults.include_urls));
                    setShareIncludeScroll(Boolean(resp.share_defaults.include_scroll));
                    setShareIncludeScreenshot(Boolean(resp.share_defaults.include_screenshot));
                    setShareIncludeMhtml(Boolean(resp.share_defaults.include_mhtml));
                }
                setShareSensitivePromptAck(Boolean(resp.share_sensitive_prompt_ack));
            }
            catch {
                setDeveloperMode(false);
                setDeveloperModeForced(false);
            }
        })();
    }, []);
    useEffect(() => {
        void loadWorkbenchState();
    }, []);
    useEffect(() => {
        const handleExitCache = () => {
            const liveTabId = liveState.tab_id;
            const liveTab = liveTabId
                ? workbenchTabs.find((row) => row.tab_id === liveTabId)
                : null;
            (async () => {
                try {
                    if (liveState.attached && liveTab) {
                        await startOfflineCache(liveTab, "app_exit");
                    }
                }
                finally {
                    await nativeCall("app.requestExit", {});
                }
            })();
        };
        window.addEventListener("app-exit-cache", handleExitCache);
        return () => {
            window.removeEventListener("app-exit-cache", handleExitCache);
        };
    }, [liveState.attached, liveState.tab_id, workbenchTabs]);
    useEffect(() => {
        const drainQueue = () => {
            const queue = window.__externalOpenUrlQueue;
            if (!Array.isArray(queue) || queue.length === 0)
                return;
            const pending = queue.splice(0, queue.length);
            for (const entry of pending) {
                const url = entry && typeof entry.url === "string" ? entry.url : "";
                if (url.trim()) {
                    void openUrlFromExternal(url);
                }
            }
        };
        drainQueue();
        const handleExternalOpenUrl = () => {
            drainQueue();
        };
        window.addEventListener("external-open-url", handleExternalOpenUrl);
        return () => {
            window.removeEventListener("external-open-url", handleExternalOpenUrl);
        };
    }, [activeTabId, activeWorkspaceId, workbenchPanes, workspaces.length]);
    useEffect(() => {
        let alive = true;
        const tick = async () => {
            if (!alive)
                return;
            await refreshLiveState({ silent: true });
        };
        const id = window.setInterval(tick, 800);
        void tick();
        return () => {
            alive = false;
            window.clearInterval(id);
        };
    }, []);
    useEffect(() => {
        panesRef.current = workbenchPanes;
    }, [workbenchPanes]);
    useEffect(() => {
        setPanePreviewModes((prev) => {
            const next = {};
            const ids = new Set(workbenchPanes.map((pane) => pane.pane_id));
            let changed = false;
            for (const [key, value] of Object.entries(prev)) {
                if (ids.has(key)) {
                    next[key] = value;
                }
                else {
                    changed = true;
                }
            }
            return changed ? next : prev;
        });
    }, [workbenchPanes]);
    useEffect(() => {
        if (!liveState.attached || !liveState.pane_id)
            return;
        const handleResize = () => {
            void syncLiveBounds(liveState.pane_id);
        };
        window.addEventListener("resize", handleResize);
        return () => {
            window.removeEventListener("resize", handleResize);
        };
    }, [liveState.attached, liveState.pane_id]);
    useEffect(() => {
        const handleMove = (event) => {
            const drag = dragStateRef.current;
            if (!drag)
                return;
            const pane = panesRef.current.find((item) => item.pane_id === drag.pane_id);
            if (!pane)
                return;
            const bounds = canvasRef.current?.getBoundingClientRect();
            const dx = event.clientX - drag.startMouseX;
            const dy = event.clientY - drag.startMouseY;
            const minW = 160;
            const minH = 120;
            if (drag.mode === "move") {
                let nextX = drag.startX + dx;
                let nextY = drag.startY + dy;
                if (bounds) {
                    nextX = Math.max(0, Math.min(nextX, bounds.width - drag.startW));
                    nextY = Math.max(0, Math.min(nextY, bounds.height - drag.startH));
                }
                setWorkbenchPanes((prev) => prev.map((item) => item.pane_id === drag.pane_id ? { ...item, x: nextX, y: nextY } : item));
            }
            else {
                let nextW = drag.startW + dx;
                let nextH = drag.startH + dy;
                if (bounds) {
                    nextW = Math.min(nextW, bounds.width - drag.startX);
                    nextH = Math.min(nextH, bounds.height - drag.startY);
                }
                nextW = Math.max(minW, nextW);
                nextH = Math.max(minH, nextH);
                setWorkbenchPanes((prev) => prev.map((item) => item.pane_id === drag.pane_id ? { ...item, w: nextW, h: nextH } : item));
            }
        };
        const handleUp = () => {
            const drag = dragStateRef.current;
            if (!drag)
                return;
            dragStateRef.current = null;
            document.body.style.userSelect = "";
            const pane = panesRef.current.find((item) => item.pane_id === drag.pane_id);
            if (pane) {
                void persistPaneLayout(pane);
            }
        };
        window.addEventListener("mousemove", handleMove);
        window.addEventListener("mouseup", handleUp);
        return () => {
            window.removeEventListener("mousemove", handleMove);
            window.removeEventListener("mouseup", handleUp);
        };
    }, []);
    useEffect(() => {
        // Address bar draft/committed separation: do NOT overwrite when user is editing.
        // Only sync when focus is outside the address bar (addressBarEditing=false).
        if (addressBarEditingRef.current) {
            console.debug("ui:addressbar:skip-sync editing=true");
            return;
        }
        if (!activeTabId) {
            setAddressValue("");
            return;
        }
        if (activePaneIsOfflinePreview) {
            setAddressValue(`offline://${activeTabId}`);
            return;
        }
        if (liveState.attached && liveState.tab_id === activeTabId) {
            setAddressValue(liveState.url ?? "");
            return;
        }
        const tab = workbenchTabs.find((row) => row.tab_id === activeTabId);
        setAddressValue(tab?.url_last ?? "");
    }, [activeTabId, activePaneIsOfflinePreview, liveState, workbenchTabs]);
    useEffect(() => {
        if (!liveState.attached || !liveState.tab_id)
            return;
        const tab = workbenchTabs.find((row) => row.tab_id === liveState.tab_id);
        if (!tab)
            return;
        if (liveState.url && tab.url_last !== liveState.url) {
            void updateTabUrl(liveState.tab_id, liveState.url);
        }
        if (liveState.title && tab.title_last !== liveState.title) {
            void updateTabTitle(liveState.tab_id, liveState.title);
        }
    }, [liveState, workbenchTabs]);
    useEffect(() => {
        if (!liveState.attached || !liveState.tab_id)
            return;
        const tab = workbenchTabs.find((row) => row.tab_id === liveState.tab_id);
        if (!tab)
            return;
        const nextState = liveState.loading ? "live_loading" : "live_ready";
        if (tab.resume_state !== nextState) {
            void updateTabResumeState(liveState.tab_id, nextState);
        }
    }, [liveState.attached, liveState.loading, liveState.tab_id, workbenchTabs]);
    useEffect(() => {
        if (!liveState.attached || liveState.loading || !liveState.tab_id)
            return;
        const tab = workbenchTabs.find((row) => row.tab_id === liveState.tab_id);
        if (!tab || !tab.last_scroll || typeof tab.last_scroll !== "object")
            return;
        const scrollY = typeof tab.last_scroll.y === "number" ? tab.last_scroll.y : null;
        const scrollRatio = typeof tab.last_scroll.ratio === "number" ? tab.last_scroll.ratio : null;
        if (scrollY === null && scrollRatio === null)
            return;
        const gen = liveState.attach_generation;
        if (liveScrollRestoreRef.current[tab.tab_id] === gen)
            return;
        liveScrollRestoreRef.current[tab.tab_id] = gen;
        const params = { timeout_ms: 3000 };
        if (scrollY !== null) {
            params.scroll_y = scrollY;
        }
        else if (scrollRatio !== null) {
            params.scroll_ratio = scrollRatio;
        }
        void callLive("live.restoreScroll", params, { timeoutMs: 3500, silent: true });
    }, [
        liveState.attached,
        liveState.loading,
        liveState.tab_id,
        liveState.attach_generation,
        workbenchTabs
    ]);
    useEffect(() => {
        const defaults = { workbench: true, tabs: true, timeline: true, templates: true };
        const prefs = activeWorkspace?.ui_prefs;
        if (prefs &&
            typeof prefs === "object" &&
            prefs.sidebar_sections &&
            typeof prefs.sidebar_sections === "object") {
            setSidebarSectionsOpen({ ...defaults, ...prefs.sidebar_sections });
        }
        else {
            setSidebarSectionsOpen(defaults);
        }
    }, [activeWorkspaceId, activeWorkspace?.ui_prefs]);
    useEffect(() => {
        if (activeSection !== "Settings")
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
    }, [activeSection, settingsSection, logFilter, effectiveDeveloperMode]);
    useEffect(() => {
        if (activeSection !== "Settings")
            return;
        if (settingsSection !== "About")
            return;
        void refreshBuildInfo();
    }, [activeSection, settingsSection]);
    useEffect(() => {
        if (activeSection !== "Templates")
            return;
        void refreshTemplates();
    }, [activeSection]);
    useEffect(() => {
        if (activeSection !== "Workspace")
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
    }, [activeSection, workspaceSchemaId]);
    useEffect(() => {
        if (activeSection !== "Workspace")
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
    }, [activeSection, workspaceSchemaId, workspaceSchemas, workspaceViewId]);
    useEffect(() => {
        if (activeSection !== "Workbench" && activeSection !== "Timeline")
            return;
        void refreshSnapshots();
    }, [activeSection]);
    useEffect(() => {
        if (activeSection !== "Workbench" && activeSection !== "Workspace")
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
    }, [activeSection]);
    useEffect(() => {
        if (activeSection !== "Workspace")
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
    }, [activeSection, workspaceSchemaId, selectedPageId, workspaceRows]);
    useEffect(() => {
        setSystemBlockExpanded({});
        setSystemBlockDetails({});
    }, [selectedPageId]);
    useEffect(() => {
        if (activeSection !== "Workspace")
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
    }, [activeSection, workspaceSchemaId, selectedRowId]);
    function pickTabColor() {
        const palette = [
            "#0f766e",
            "#1d4ed8",
            "#7c3aed",
            "#b45309",
            "#be123c",
            "#0f766e",
            "#3f6212",
            "#b91c1c"
        ];
        return palette[workbenchTabs.length % palette.length];
    }
    function normalizeLiveState(state) {
        return {
            attached: Boolean(state?.attached),
            pane_id: state?.pane_id ?? null,
            tab_id: state?.tab_id ?? null,
            url: state?.url ?? "",
            title: state?.title ?? "",
            can_back: Boolean(state?.can_back),
            can_forward: Boolean(state?.can_forward),
            loading: Boolean(state?.loading),
            attached_count: state?.attached_count ?? 0,
            attach_generation: state?.attach_generation ?? 0
        };
    }
    function getOfflineArtifacts(tab) {
        if (!tab || !tab.offline_artifacts || typeof tab.offline_artifacts !== "object") {
            return null;
        }
        return tab.offline_artifacts;
    }
    function hasOfflineMhtml(tab) {
        const artifacts = getOfflineArtifacts(tab);
        return Boolean(artifacts && typeof artifacts.mhtml_relpath === "string");
    }
    function getEffectiveResumeState(tab) {
        if (!tab)
            return "unloaded";
        const state = tab.resume_state || "unloaded";
        if (state.startsWith("live_")) {
            if (!liveState.attached || liveState.tab_id !== tab.tab_id) {
                return hasOfflineMhtml(tab) ? "offline_ready" : "unloaded";
            }
        }
        return state;
    }
    function offlineAssetUrl(workspaceId, relpath) {
        const trimmed = relpath.replace(/^\/+/, "");
        return `app://offline/${workspaceId}/${trimmed}`;
    }
    function offlinePreviewUrl(workspaceId, tab) {
        const scroll = tab.last_scroll && typeof tab.last_scroll === "object" ? tab.last_scroll : null;
        const scrollY = typeof scroll?.y === "number" ? scroll.y : null;
        const scrollRatio = typeof scroll?.ratio === "number" ? scroll.ratio : null;
        const params = [];
        if (scrollY !== null) {
            params.push(`y=${scrollY}`);
        }
        else if (scrollRatio !== null) {
            params.push(`ratio=${scrollRatio}`);
        }
        const qs = params.length ? `?${params.join("&")}` : "";
        return `app://offline/${workspaceId}/preview/${tab.tab_id}${qs}`;
    }
    function offlineUnavailableReason(tab) {
        const artifacts = getOfflineArtifacts(tab);
        if (!artifacts)
            return "";
        const code = typeof artifacts.last_error_code === "string" ? artifacts.last_error_code : "";
        const message = typeof artifacts.last_error_message === "string" ? artifacts.last_error_message : "";
        if (code && message)
            return `${code}: ${message}`;
        return code || message;
    }
    async function loadWorkbenchState() {
        setWorkbenchLoading(true);
        setWorkbenchError("");
        try {
            const resp = await nativeCall("state.getWorkbenchState");
            if (!resp.ok)
                throw new Error("Failed to load workbench state.");
            setWorkspaces(resp.workspaces ?? []);
            setActiveWorkspaceId(resp.active_workspace_id ?? "");
            setWorkbenchTabs(resp.tabs ?? []);
            setWorkbenchPanes(resp.panes ?? []);
            setActiveTabId(resp.active_tab_id ?? "");
            setLiveState(normalizeLiveState(resp.live ?? null));
        }
        catch (e) {
            setWorkbenchError(e.message);
        }
        finally {
            setWorkbenchLoading(false);
        }
    }
    function withTimeout(promise, timeoutMs, label) {
        return new Promise((resolve, reject) => {
            const timer = window.setTimeout(() => {
                reject(new Error(`${label} timed out after ${timeoutMs}ms`));
            }, timeoutMs);
            promise
                .then((value) => {
                window.clearTimeout(timer);
                resolve(value);
            })
                .catch((err) => {
                window.clearTimeout(timer);
                reject(err);
            });
        });
    }
    async function callLive(method, params, opts) {
        const timeoutMs = opts?.timeoutMs ?? 5000;
        try {
            const resp = await withTimeout(nativeCall(method, params), timeoutMs, method);
            if (!opts?.silent) {
                setLiveError("");
            }
            return resp;
        }
        catch (e) {
            if (!opts?.silent) {
                setLiveError(`${method} failed: ${e.message}`);
            }
            return null;
        }
    }
    async function refreshLiveState(opts) {
        const resp = await callLive("live.getState", {}, {
            timeoutMs: 2000,
            silent: opts?.silent ?? false
        });
        if (!resp) {
            if (!opts?.silent) {
                setLiveState(normalizeLiveState(null));
            }
            return;
        }
        setLiveState(normalizeLiveState(resp.state));
    }
    function getPaneBounds(paneId) {
        const element = document.querySelector(`[data-pane-id="${paneId}"]`);
        if (!element)
            return null;
        const rect = element.getBoundingClientRect();
        const scale = window.devicePixelRatio || 1;
        return {
            x: Math.round(rect.left * scale),
            y: Math.round(rect.top * scale),
            w: Math.round(rect.width * scale),
            h: Math.round(rect.height * scale)
        };
    }
    async function syncLiveBounds(paneId) {
        if (!liveState.attached || liveState.pane_id !== paneId)
            return;
        const bounds = getPaneBounds(paneId);
        if (!bounds)
            return;
        await callLive("live.setBounds", { bounds }, { timeoutMs: 2000, silent: true });
    }
    async function attachLive(pane) {
        console.debug("ui:attach-live:start pane_id=", pane.pane_id, "tab_id=", pane.tab_id);
        setLiveError("");
        if (liveState.attached &&
            liveState.tab_id &&
            liveState.tab_id !== pane.tab_id) {
            await maybeCacheLiveTab("tab_blur");
        }
        const bounds = getPaneBounds(pane.pane_id);
        if (!bounds) {
            setLiveError("Live attach failed: pane bounds unavailable.");
            return;
        }
        const resp = await callLive("live.attach", {
            pane_id: pane.pane_id,
            tab_id: pane.tab_id,
            bounds
        });
        if (!resp)
            return;
        setLiveState(normalizeLiveState(resp.state));
        setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "screenshot" }));
        await updateTabResumeState(pane.tab_id, "live_loading");
        await selectTab(pane.tab_id, { skipCache: true });
        // After successful attach, navigate to the tab's url_last so user sees content.
        // This is the key fix: Load Live = attach + navigate in a single action.
        const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
        const targetUrl = tab?.url_last ?? "";
        if (targetUrl) {
            console.debug("ui:attach-live:navigate url=", targetUrl);
            await callLive("live.navigate", { url: targetUrl }, { timeoutMs: 5000, silent: true });
            await refreshLiveState({ silent: true });
        }
        console.debug("ui:attach-live:done");
    }
    async function detachLive(opts) {
        setLiveError("");
        const prevTabId = liveState.tab_id;
        if (!opts?.skipCache && liveState.attached) {
            await maybeCacheLiveTab("live_detach");
        }
        await callLive("live.detach", {});
        await refreshLiveState({ silent: true });
        if (prevTabId) {
            const tab = workbenchTabs.find((row) => row.tab_id === prevTabId) || null;
            const artifacts = getOfflineArtifacts(tab);
            let nextState = "unloaded";
            if (hasOfflineMhtml(tab)) {
                nextState = "offline_ready";
            }
            else if (artifacts) {
                nextState = "offline_unavailable";
            }
            await updateTabResumeState(prevTabId, nextState);
        }
    }
    async function navigateLive(url) {
        if (!liveAttachedToActive) {
            setLiveError("Live pane is not attached. Click Load Live to continue.");
            return;
        }
        const resp = await callLive("live.navigate", { url });
        if (!resp)
            return;
        await refreshLiveState({ silent: true });
    }
    async function commitAddress() {
        console.debug("ui:commit-address:start");
        const nextUrl = addressValue.trim();
        // Clear editing state on commit (Enter/Set pressed)
        setAddressBarEditing(false);
        addressBarEditingRef.current = false;
        if (!activeTabId)
            return;
        if (activePaneIsOfflinePreview) {
            setLiveError("Exit offline preview to edit the address.");
            return;
        }
        await updateTabUrl(activeTabId, nextUrl);
        if (liveAttachedToActive && nextUrl) {
            await navigateLive(nextUrl);
            return;
        }
        if (!liveAttachedToActive && nextUrl) {
            setLiveError("Live pane is not attached. Click Load Live to navigate.");
        }
    }
    async function updateWorkspacePrefs(nextPrefs) {
        if (!activeWorkspaceId)
            return;
        const base = activeWorkspace?.ui_prefs && typeof activeWorkspace.ui_prefs === "object"
            ? activeWorkspace.ui_prefs
            : {};
        const merged = { ...base, ...nextPrefs };
        setWorkspaces((prev) => prev.map((workspace) => workspace.workspace_id === activeWorkspaceId
            ? { ...workspace, ui_prefs: merged }
            : workspace));
        try {
            await nativeCall("workspace.update", {
                workspace_id: activeWorkspaceId,
                ui_prefs: merged
            });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    function toggleSidebarSection(section) {
        setSidebarSectionsOpen((prev) => {
            const next = { ...prev, [section]: !prev[section] };
            void updateWorkspacePrefs({ sidebar_sections: next });
            return next;
        });
    }
    async function createWorkspace() {
        console.log("ui:create-workspace:click");
        if (workspaceCreating) {
            console.log("ui:create-workspace:already-creating");
            return;
        }
        setWorkspaceCreating(true);
        setWorkspaceActionError("");
        try {
            // Auto-generate workspace name
            const existingCount = workspaces.length;
            const autoName = existingCount === 0 ? "My Workspace" : `Workspace ${existingCount + 1}`;
            console.log("ui:create-workspace:calling-ipc name=", autoName);
            const resp = await nativeCall("workspace.create", {
                name: autoName,
                set_default: workspaces.length === 0
            }, { timeoutMs: 15000 });
            console.log("ui:create-workspace:ipc-success workspace_id=", resp.workspace?.workspace_id);
            const workspace = resp.workspace;
            setWorkspaces((prev) => [...prev, workspace]);
            await switchWorkspace(workspace.workspace_id);
            console.log("ui:create-workspace:switched");
        }
        catch (e) {
            const errMsg = e.message || "Failed to create workspace";
            console.error("ui:create-workspace:error", errMsg);
            setWorkspaceActionError(errMsg);
        }
        finally {
            setWorkspaceCreating(false);
        }
    }
    async function renameWorkspace(workspace) {
        const name = window.prompt("Rename workspace", workspace.name);
        if (name === null)
            return;
        setWorkspaceActionError("");
        try {
            const resp = await nativeCall("workspace.update", { workspace_id: workspace.workspace_id, name: name.trim() || workspace.name });
            setWorkspaces((prev) => prev.map((row) => (row.workspace_id === workspace.workspace_id ? resp.workspace : row)));
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function copyWorkspace(workspace) {
        const name = window.prompt("Copy workspace as", `Copy of ${workspace.name}`);
        if (name === null)
            return;
        setWorkspaceActionError("");
        try {
            await nativeCall("workspace.copy", {
                workspace_id: workspace.workspace_id,
                name: name.trim()
            });
            await loadWorkbenchState();
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function deleteWorkspace(workspace) {
        if (!window.confirm(`Delete workspace "${workspace.name}"?`))
            return;
        setWorkspaceActionError("");
        try {
            await nativeCall("workspace.delete", { workspace_id: workspace.workspace_id });
            await loadWorkbenchState();
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function setDefaultWorkspace(workspaceId) {
        if (!workspaceId)
            return;
        setWorkspaceActionError("");
        try {
            await nativeCall("workspace.setDefault", { workspace_id: workspaceId });
            await loadWorkbenchState();
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function switchWorkspace(workspaceId) {
        if (!workspaceId || workspaceId === activeWorkspaceId)
            return;
        setWorkspaceActionError("");
        if (liveState.attached) {
            await maybeCacheLiveTab("workspace_switch");
            await detachLive({ skipCache: true });
        }
        setActiveWorkspaceId(workspaceId);
        setActiveTabId("");
        setWorkbenchTabs([]);
        setWorkbenchPanes([]);
        setPanePreviewModes({});
        setOfflineCacheState(null);
        try {
            await nativeCall("workspace.switch", { workspace_id: workspaceId });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
        finally {
            await loadWorkbenchState();
        }
    }
    // Default URL for new tabs - ensures "Load Live" immediately works with a valid destination.
    const DEFAULT_NEW_TAB_URL = "https://www.bing.com/";
    async function createWorkbenchTab() {
        console.debug("ui:create-tab:start");
        if (!activeWorkspaceId) {
            setWorkspaceActionError("Create a workspace first.");
            return;
        }
        setWorkspaceActionError("");
        try {
            // Create tab with default bing URL so Load Live works immediately
            const resp = await nativeCall("tab.create", {
                workspace_id: activeWorkspaceId,
                title_last: "New tab",
                url_last: DEFAULT_NEW_TAB_URL,
                color: pickTabColor(),
                resume_state: "unloaded"
            });
            const tab = resp.tab;
            console.debug("ui:create-tab:created tab_id=", tab.tab_id, "url_last=", tab.url_last);
            setWorkbenchTabs((prev) => [...prev, tab]);
            // Auto-create pane for the new tab so Load Live is immediately available.
            // This ensures user doesn't see "Load Live disabled" right after creating a tab.
            let x = 40;
            let y = 40;
            if (canvasRef.current) {
                const bounds = canvasRef.current.getBoundingClientRect();
                const width = 420;
                const height = 280;
                x = Math.max(0, (bounds.width - width) * 0.5);
                y = Math.max(0, (bounds.height - height) * 0.2);
            }
            const paneResp = await nativeCall("pane.create", {
                workspace_id: activeWorkspaceId,
                tab_id: tab.tab_id,
                x,
                y,
                w: 420,
                h: 280,
                is_focused: true
            });
            const pane = paneResp.pane;
            console.debug("ui:create-tab:pane-created pane_id=", pane.pane_id);
            setWorkbenchPanes((prev) => [...prev, pane]);
            // Select the new tab (making it activeTab)
            await selectTab(tab.tab_id, { skipCache: true });
            console.debug("ui:create-tab:done activeTabId=", tab.tab_id);
        }
        catch (e) {
            console.error("ui:create-tab:error", e);
            setWorkspaceActionError(e.message);
        }
    }
    async function setActiveTabRaw(tabId) {
        setActiveTabId(tabId);
        if (!activeWorkspaceId || !tabId)
            return;
        try {
            await nativeCall("tab.setActive", { workspace_id: activeWorkspaceId, tab_id: tabId });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function selectTab(tabId, opts) {
        if (!tabId || tabId === activeTabId)
            return;
        if (!opts?.skipCache && liveState.attached && liveState.tab_id !== tabId) {
            await maybeCacheLiveTab("tab_blur");
        }
        await setActiveTabRaw(tabId);
    }
    async function updateTabUrl(tabId, nextUrl) {
        if (!tabId)
            return;
        setWorkbenchTabs((prev) => prev.map((tab) => (tab.tab_id === tabId ? { ...tab, url_last: nextUrl } : tab)));
        try {
            await nativeCall("tab.update", { tab_id: tabId, url_last: nextUrl });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function updateTabTitle(tabId, nextTitle) {
        if (!tabId)
            return;
        setWorkbenchTabs((prev) => prev.map((tab) => (tab.tab_id === tabId ? { ...tab, title_last: nextTitle } : tab)));
        try {
            await nativeCall("tab.update", { tab_id: tabId, title_last: nextTitle });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function updateTabResumeState(tabId, resumeState) {
        if (!tabId)
            return;
        setWorkbenchTabs((prev) => prev.map((tab) => (tab.tab_id === tabId ? { ...tab, resume_state: resumeState } : tab)));
        try {
            await nativeCall("tab.update", { tab_id: tabId, resume_state: resumeState });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function deleteTab(tabId) {
        if (!tabId)
            return;
        const target = workbenchTabs.find((tab) => tab.tab_id === tabId);
        if (target && !window.confirm(`Close tab "${target.title_last || "Untitled"}"?`))
            return;
        setWorkspaceActionError("");
        try {
            const panesToDelete = workbenchPanes.filter((pane) => pane.tab_id === tabId);
            for (const pane of panesToDelete) {
                await nativeCall("pane.delete", { pane_id: pane.pane_id });
            }
            await nativeCall("tab.delete", { tab_id: tabId });
            setWorkbenchTabs((prev) => prev.filter((tab) => tab.tab_id !== tabId));
            setWorkbenchPanes((prev) => prev.filter((pane) => pane.tab_id !== tabId));
            if (activeTabId === tabId) {
                const nextTab = workbenchTabs.find((tab) => tab.tab_id !== tabId);
                setActiveTabId(nextTab?.tab_id ?? "");
                if (nextTab?.tab_id && activeWorkspaceId) {
                    await nativeCall("tab.setActive", {
                        workspace_id: activeWorkspaceId,
                        tab_id: nextTab.tab_id
                    });
                }
            }
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function reorderTabs(sourceId, targetId) {
        if (!activeWorkspaceId)
            return;
        if (!sourceId || !targetId || sourceId === targetId)
            return;
        const ordered = [...sortedWorkbenchTabs];
        const fromIndex = ordered.findIndex((tab) => tab.tab_id === sourceId);
        const toIndex = ordered.findIndex((tab) => tab.tab_id === targetId);
        if (fromIndex === -1 || toIndex === -1)
            return;
        const [moved] = ordered.splice(fromIndex, 1);
        ordered.splice(toIndex, 0, moved);
        const orderedIds = ordered.map((tab) => tab.tab_id);
        setWorkbenchTabs(ordered.map((tab, idx) => ({
            ...tab,
            position: idx
        })));
        try {
            await nativeCall("tab.reorder", { workspace_id: activeWorkspaceId, tab_ids: orderedIds });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    function handleTabDragStart(tabId, event) {
        setDraggingTabId(tabId);
        event.dataTransfer.setData("text/plain", tabId);
        event.dataTransfer.effectAllowed = "move";
    }
    function handleTabDragOver(tabId, event) {
        if (!draggingTabId || draggingTabId === tabId)
            return;
        event.preventDefault();
        setTabDropTargetId(tabId);
    }
    async function handleTabDrop(tabId, event) {
        event.preventDefault();
        if (!draggingTabId || draggingTabId === tabId)
            return;
        await reorderTabs(draggingTabId, tabId);
        setTabDropTargetId(null);
    }
    function handleTabDragEnd() {
        setDraggingTabId(null);
        setTabDropTargetId(null);
    }
    async function createPaneForTab(tabId, x, y) {
        if (!activeWorkspaceId || !tabId)
            return;
        try {
            const resp = await nativeCall("pane.create", {
                workspace_id: activeWorkspaceId,
                tab_id: tabId,
                x,
                y,
                w: 420,
                h: 280,
                is_focused: true
            });
            const pane = resp.pane;
            setWorkbenchPanes((prev) => [...prev, pane]);
            await focusPane(pane.pane_id);
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    function handleCanvasDragOver(event) {
        if (!draggingTabId)
            return;
        event.preventDefault();
        event.dataTransfer.dropEffect = "copy";
    }
    async function handleCanvasDrop(event) {
        event.preventDefault();
        const tabId = draggingTabId || event.dataTransfer.getData("text/plain");
        setDraggingTabId(null);
        setTabDropTargetId(null);
        if (!tabId || !canvasRef.current)
            return;
        const bounds = canvasRef.current.getBoundingClientRect();
        const width = 420;
        const height = 280;
        let x = event.clientX - bounds.left - width / 2;
        let y = event.clientY - bounds.top - height / 2;
        x = Math.max(0, Math.min(x, bounds.width - width));
        y = Math.max(0, Math.min(y, bounds.height - height));
        await createPaneForTab(tabId, x, y);
    }
    function startPaneDrag(event, pane, mode) {
        if (event.button !== 0)
            return;
        event.stopPropagation();
        dragStateRef.current = {
            pane_id: pane.pane_id,
            mode,
            startMouseX: event.clientX,
            startMouseY: event.clientY,
            startX: pane.x,
            startY: pane.y,
            startW: pane.w,
            startH: pane.h
        };
        document.body.style.userSelect = "none";
        void focusPane(pane.pane_id);
    }
    async function persistPaneLayout(pane) {
        try {
            await nativeCall("pane.update", {
                pane_id: pane.pane_id,
                x: pane.x,
                y: pane.y,
                w: pane.w,
                h: pane.h
            });
            await syncLiveBounds(pane.pane_id);
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function focusPane(paneId) {
        if (!activeWorkspaceId || !paneId)
            return;
        setWorkbenchPanes((prev) => {
            const maxZ = prev.reduce((acc, item) => Math.max(acc, item.z_index), 0);
            return prev.map((item) => item.pane_id === paneId
                ? { ...item, is_focused: true, z_index: maxZ + 1 }
                : { ...item, is_focused: false });
        });
        try {
            await nativeCall("pane.focus", { workspace_id: activeWorkspaceId, pane_id: paneId });
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    async function deletePane(paneId) {
        if (!paneId)
            return;
        setWorkspaceActionError("");
        try {
            await nativeCall("pane.delete", { pane_id: paneId });
            setWorkbenchPanes((prev) => prev.filter((pane) => pane.pane_id !== paneId));
        }
        catch (e) {
            setWorkspaceActionError(e.message);
        }
    }
    const tabContent = (() => {
        switch (activeSection) {
            case "Workbench": {
                const hasWorkspace = Boolean(activeWorkspaceId);
                return (_jsxs("div", { className: "workbench-shell", children: [workbenchLoading ? (_jsx("div", { className: "workbench-banner", children: "Loading workbench..." })) : null, workbenchError ? (_jsx("div", { className: "workbench-banner error", children: workbenchError })) : null, liveError ? _jsx("div", { className: "workbench-banner error", children: liveError }) : null, !hasWorkspace ? (_jsxs("div", { className: "workbench-empty", children: [_jsx("div", { className: "workbench-empty-title", children: "Create your first workspace" }), _jsx("div", { className: "muted", children: "Workspaces store tabs, panes, and offline cache state." }), _jsx("button", { onClick: () => void createWorkspace(), disabled: workspaceCreating, children: workspaceCreating ? "Creating..." : "Create workspace" }), workspaceActionError ? (_jsx("div", { className: "muted", style: { marginTop: 8, color: "#ef4444" }, children: workspaceActionError })) : null] })) : (_jsxs("div", { className: `workbench-canvas ${draggingTabId ? "dragging" : ""}`, ref: canvasRef, onDragOver: handleCanvasDragOver, onDrop: (event) => void handleCanvasDrop(event), children: [sortedWorkbenchPanes.map((pane) => {
                                    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) || null;
                                    const resumeState = getEffectiveResumeState(tab);
                                    const isLivePane = liveState.attached && liveState.pane_id === pane.pane_id;
                                    const isLiveTab = liveState.attached && liveState.tab_id === pane.tab_id;
                                    const showUnloaded = resumeState === "unloaded" && !isLivePane;
                                    const showOfflineReady = resumeState === "offline_ready" && !isLivePane;
                                    const showOfflineUnavailable = resumeState === "offline_unavailable" && !isLivePane;
                                    const artifacts = getOfflineArtifacts(tab);
                                    const screenshotRel = artifacts && typeof artifacts.screenshot_relpath === "string"
                                        ? artifacts.screenshot_relpath
                                        : "";
                                    const screenshotUrl = screenshotRel && activeWorkspaceId
                                        ? offlineAssetUrl(activeWorkspaceId, screenshotRel)
                                        : "";
                                    const canOfflinePreview = resumeState === "offline_ready" &&
                                        artifacts &&
                                        typeof artifacts.mhtml_relpath === "string";
                                    const previewMode = panePreviewModes[pane.pane_id] ?? "screenshot";
                                    const showOfflinePreview = Boolean(canOfflinePreview) &&
                                        previewMode === "offline" &&
                                        !isLivePane &&
                                        Boolean(activeWorkspaceId);
                                    const cacheState = offlineCacheState && offlineCacheState.tab_id === tab?.tab_id
                                        ? offlineCacheState
                                        : null;
                                    const cacheRunning = cacheState?.state === "running";
                                    const cacheBusy = offlineCacheState?.state === "running";
                                    const cacheError = cacheState?.state === "failed" || cacheState?.state === "timeout"
                                        ? cacheState.error || "Offline cache failed"
                                        : "";
                                    const offlineReason = offlineUnavailableReason(tab);
                                    return (_jsxs("div", { className: `pane ${pane.is_focused ? "focused" : ""} ${isLivePane ? "live" : ""}`, style: {
                                            left: pane.x,
                                            top: pane.y,
                                            width: pane.w,
                                            height: pane.h,
                                            zIndex: pane.z_index
                                        }, "data-pane-id": pane.pane_id, onMouseDown: () => void focusPane(pane.pane_id), children: [_jsxs("div", { className: "pane-header", onMouseDown: (event) => startPaneDrag(event, pane, "move"), children: [_jsx("span", { className: "pane-color", style: { background: tab?.color || "#94a3b8" } }), _jsx("span", { className: "pane-title", children: tab?.title_last || "Untitled tab" }), isLivePane ? _jsx("span", { className: "pane-live-label", children: "Live" }) : null, showUnloaded ? _jsx("span", { className: "pane-dot unloaded" }) : null, !showUnloaded && showOfflineReady ? (_jsx("span", { className: "pane-dot offline" })) : null, showOfflineUnavailable ? (_jsx("span", { className: "pane-dot unavailable" })) : null, _jsx("button", { className: "pane-close", onClick: (event) => {
                                                            event.stopPropagation();
                                                            void deletePane(pane.pane_id);
                                                        }, children: "x" })] }), _jsx("div", { className: `pane-body ${showOfflinePreview ? "offline-preview" : ""}`, onClick: () => {
                                                    if (showOfflineReady && !isLivePane) {
                                                        setPanePreviewModes((prev) => ({
                                                            ...prev,
                                                            [pane.pane_id]: "offline"
                                                        }));
                                                    }
                                                }, children: showOfflinePreview && tab && activeWorkspaceId ? (_jsxs(_Fragment, { children: [_jsx("iframe", { className: "pane-offline-frame", title: `Offline preview ${tab.tab_id}`, src: offlinePreviewUrl(activeWorkspaceId, tab) }), _jsxs("div", { className: "pane-offline-banner", children: [_jsx("span", { children: "Offline preview" }), _jsx("button", { onClick: (event) => {
                                                                        event.stopPropagation();
                                                                        void attachLive(pane);
                                                                    }, children: "Load Live" })] })] })) : (_jsxs(_Fragment, { children: [screenshotUrl ? (_jsx("img", { className: "pane-screenshot", src: screenshotUrl, alt: "Offline screenshot" })) : null, _jsxs("div", { className: "pane-placeholder", children: [_jsx("div", { className: "pane-placeholder-title", children: tab?.title_last || "Untitled tab" }), _jsx("div", { className: "pane-placeholder-url", children: tab?.url_last || "No URL set" }), _jsx("div", { className: "pane-placeholder-meta", children: resumeState.replace("_", " ") }), showOfflineUnavailable ? (_jsxs("div", { className: "pane-placeholder-warning", children: ["Offline unavailable", offlineReason ? `: ${offlineReason}` : ""] })) : null, cacheRunning ? (_jsxs("div", { className: "pane-op", children: [_jsx("span", { className: "muted", children: cacheState?.status?.message || "Caching offline..." }), _jsx("button", { onClick: () => void cancelOfflineCache(), children: "Cancel" })] })) : null, cacheError ? (_jsxs("div", { className: "pane-op", children: [_jsx("span", { className: "muted", children: cacheError }), _jsx("button", { onClick: () => {
                                                                                if (tab)
                                                                                    void startOfflineCache(tab, "manual");
                                                                            }, children: "Retry" }), _jsx("button", { onClick: () => void copyDiagnostics("offline_cache", {
                                                                                op_id: cacheState?.op_id,
                                                                                tab_id: tab?.tab_id,
                                                                                pane_id: pane.pane_id,
                                                                                workspace_id: activeWorkspaceId,
                                                                                reason: cacheState?.reason,
                                                                                max_mhtml_mb: offlineCacheMaxMb,
                                                                                capture_mhtml: true,
                                                                                capture_screenshot: true,
                                                                                capture_scroll: true,
                                                                                status: cacheState?.status
                                                                            }), children: "Copy diagnostics" })] })) : null, _jsxs("div", { className: "pane-actions", children: [_jsx("button", { disabled: !showOfflineReady, onClick: (event) => {
                                                                                event.stopPropagation();
                                                                                setPanePreviewModes((prev) => ({
                                                                                    ...prev,
                                                                                    [pane.pane_id]: "offline"
                                                                                }));
                                                                            }, children: "Offline preview" }), _jsx("button", { disabled: !isLiveTab || cacheBusy, onClick: (event) => {
                                                                                event.stopPropagation();
                                                                                if (tab)
                                                                                    void startOfflineCache(tab, "manual");
                                                                            }, children: "Cache Now" }), isLivePane ? (_jsx("button", { onClick: (event) => {
                                                                                event.stopPropagation();
                                                                                void detachLive();
                                                                            }, children: "Unload" })) : (_jsx("button", { onClick: (event) => {
                                                                                event.stopPropagation();
                                                                                void attachLive(pane);
                                                                            }, children: "Load Live" }))] })] })] })) }), _jsx("div", { className: "pane-resize", onMouseDown: (event) => startPaneDrag(event, pane, "resize") })] }, pane.pane_id));
                                }), !sortedWorkbenchPanes.length ? (_jsxs("div", { className: "workbench-empty canvas-empty", children: [_jsx("div", { className: "workbench-empty-title", children: "Drag a tab into the canvas" }), _jsx("div", { className: "muted", children: "Tabs open as offline-ready panes before you load live." })] })) : null] }))] }));
            }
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
                return (_jsxs("div", { className: "workspace-shell", children: [_jsxs("div", { className: "card workspace-sidebar", children: [_jsx("div", { className: "section-title", children: "Schemas" }), workspaceError ? _jsx("div", { className: "muted", children: workspaceError }) : null, _jsxs("div", { className: "sidebar-list", children: [workspaceSchemas.map((schema) => (_jsxs("button", { className: `sidebar-item ${workspaceSchemaId === schema.schema_id ? "active" : ""}`, onClick: () => setWorkspaceSchemaId(schema.schema_id), children: [_jsx("div", { className: "sidebar-title", children: schema.name ?? schema.schema_id }), _jsx("div", { className: "muted", children: schema.schema_id })] }, schema.schema_id))), !workspaceSchemas.length && workspaceLoading ? (_jsx("div", { className: "muted", children: "loading..." })) : null] }), _jsx("div", { className: "divider" }), _jsx("div", { className: "section-title", children: "Views" }), _jsxs("div", { className: "sidebar-list", children: [workspaceViews.map((view) => (_jsxs("button", { className: `sidebar-item ${workspaceViewId === view.view_id ? "active" : ""}`, onClick: () => setWorkspaceViewId(view.view_id), children: [_jsx("div", { className: "sidebar-title", children: view.name ?? view.view_id }), _jsx("div", { className: "muted", children: view.view_type })] }, view.view_id))), !workspaceViews.length && workspaceLoading ? (_jsx("div", { className: "muted", children: "loading..." })) : null] })] }), _jsxs("div", { className: "workspace-main", children: [shareImportBanner ? (_jsxs("div", { className: "info-banner", children: [_jsx("span", { children: shareImportBanner }), _jsx("button", { onClick: () => setShareImportBanner(""), children: "Dismiss" })] })) : null, _jsxs("div", { className: "card workspace-table", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: workspaceSchemaName || "Workspace" }), _jsx("span", { className: "muted", children: workspaceViewName }), _jsx("div", { className: "spacer" }), workspaceSchemaId === "runs" ? (_jsxs(_Fragment, { children: [_jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: reindexFromBeginning, onChange: (e) => setReindexFromBeginning(e.target.checked) }), _jsx("span", { children: "from beginning" })] }), _jsx("button", { onClick: () => void requestReindex(), disabled: workspaceLoading || reindexBusy, children: reindexBusy ? "Reindexing..." : "Reindex logs" })] })) : null, _jsx("button", { onClick: () => void refreshWorkspaceView(), disabled: workspaceLoading, children: "Refresh" }), workspaceNextCursor ? (_jsx("button", { onClick: () => void loadMoreWorkspaceRows(), disabled: workspaceLoading, children: "Load more" })) : null] }), workspaceLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, workspaceError ? _jsx("div", { className: "muted", children: workspaceError }) : null, workspaceSchemaId === "runs" ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: [_jsxs("div", { children: ["Indexer: ", _jsx("span", { className: "mono", children: indexerStatus?.state || "-" }), typeof indexerStatus?.last_offset === "number"
                                                            ? ` · offset ${indexerStatus.last_offset}`
                                                            : "", indexerStatus?.last_error ? ` · ${indexerStatus.last_error}` : ""] }), reindexOp ? (_jsxs("div", { children: ["Reindex op: ", _jsx("span", { className: "mono", children: reindexOp.state }), reindexOp.message ? ` · ${reindexOp.message}` : "", _jsx("button", { style: { marginLeft: 8 }, onClick: async () => {
                                                                try {
                                                                    await copyDiagnostics("reindex", {
                                                                        op_id: reindexLastOpId,
                                                                        from_beginning: reindexFromBeginning,
                                                                        timed_out: reindexTimedOut,
                                                                        status: reindexOp
                                                                    });
                                                                }
                                                                catch {
                                                                }
                                                            }, children: "Copy diagnostics" }), reindexTimedOut ? (_jsx("button", { style: { marginLeft: 8 }, onClick: () => void requestReindex(), disabled: workspaceLoading || reindexBusy, children: "Retry" })) : null] })) : null] })) : null, _jsxs("div", { className: "runs-table", children: [_jsx("div", { className: "runs-row runs-header", style: rowGridStyle, children: rowColumns.map((column) => (_jsx("div", { className: "cell", children: columnLabel(column) }, column))) }), workspaceRows.map((row) => (_jsx("div", { className: `runs-row ${selectedRowId === row.block_id ? "active" : ""}`, style: rowGridStyle, onClick: () => {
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
                                    }, disabled: snapshotBusy, children: snapshotBusy ? "Freezing..." : "Freeze now" }), _jsx("button", { onClick: () => void restoreSnapshot(snapshotLastId), disabled: !snapshotLastId || restoreBusy, children: restoreBusy ? "Restoring..." : "Restore Latest" }), _jsx("button", { onClick: () => void refreshSnapshots(), disabled: snapshotLoading, children: "Refresh" })] }), snapshotLastId ? (_jsxs("div", { className: "muted", children: ["Last snapshot: ", _jsx("span", { className: "mono", children: shortText(snapshotLastId, 18) })] })) : (_jsx("div", { className: "muted", children: "Capture layout + url + scroll for the WebPanel." })), snapshotError ? _jsx("div", { className: "muted", children: snapshotError }) : null, freezeOp ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: [_jsxs("div", { children: ["Freeze: ", _jsx("span", { className: "mono", children: freezeOp.state }), freezeOp.message ? ` · ${freezeOp.message}` : ""] }), _jsx("button", { onClick: async () => {
                                        try {
                                            await navigator.clipboard.writeText(JSON.stringify(freezeOp, null, 2));
                                        }
                                        catch {
                                        }
                                    }, children: "Copy diagnostics" })] })) : null, restoreError ? _jsx("div", { className: "muted", children: restoreError }) : null, restoreResult ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: [_jsxs("div", { children: ["Restore: ", restoreResult.overall_ok ? "ok" : "check failures"] }), restoreResult.results?.map((item) => (_jsxs("div", { children: [shortText(item.url || item.block_id, 48), " \u00B7 nav", " ", item.navigated_ok ? "ok" : "fail", " \u00B7 wait", " ", item.wait_ok ? "ok" : "fail", " \u00B7 scroll", " ", item.scrolled_ok ? "ok" : "fail"] }, `${item.block_id}_${item.url}`)))] })) : null, snapshotLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, snapshotListError ? _jsx("div", { className: "muted", children: snapshotListError }) : null, _jsxs("div", { className: "snapshots-table", children: [_jsxs("div", { className: "snapshots-row snapshots-header", children: [_jsx("div", { className: "cell", children: "Created" }), _jsx("div", { className: "cell", children: "Kind" }), _jsx("div", { className: "cell", children: "Reason" }), _jsx("div", { className: "cell", children: "Note" }), _jsx("div", { className: "cell", children: "Pinned" }), _jsx("div", { className: "cell", children: "Actions" })] }), snapshotRows.map((row) => {
                                    const values = row.values ?? {};
                                    const pinned = Boolean(values._pinned);
                                    return (_jsxs("div", { className: "snapshots-row", children: [_jsx("div", { className: "cell", children: formatTs(row.updated_at) || "-" }), _jsx("div", { className: "cell", children: values._kind ?? "-" }), _jsx("div", { className: "cell", children: values._reason ?? "-" }), _jsx("div", { className: "cell", children: values._note ? shortText(values._note, 40) : "-" }), _jsx("div", { className: "cell", children: pinned ? "yes" : "-" }), _jsxs("div", { className: "cell", children: [_jsx("button", { onClick: () => void restoreSnapshot(row.block_id), children: "Restore" }), _jsx("button", { onClick: () => void pinSnapshot(row.block_id, !pinned), children: pinned ? "Unpin" : "Pin" }), _jsx("button", { onClick: () => void deleteSnapshot(row.block_id, pinned), children: "Delete" })] })] }, row.block_id));
                                }), !snapshotRows.length && !snapshotLoading ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No snapshots yet." })) : null] })] }));
            case "Templates":
                return (_jsxs("div", { className: "templates-shell", children: [_jsxs("div", { className: "card templates-actions", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Templates" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => {
                                                setActiveSection("Settings");
                                                setSettingsSection("Share Defaults");
                                            }, children: "Export Template" }), _jsx("button", { onClick: () => void importShareTemplate(), disabled: shareImporting, children: shareImporting ? "Importing..." : "Import Template" }), _jsx("button", { onClick: () => void refreshTemplates(), disabled: templatesLoading, children: "Refresh" })] }), templatesError ? _jsx("div", { className: "muted", children: templatesError }) : null, templatesLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null] }), _jsxs("div", { className: "templates-grid", children: [_jsxs("div", { className: "card", children: [_jsx("div", { className: "section-title", children: "Built-in templates" }), templatesBuiltIn.length ? (_jsx("div", { className: "template-list", children: templatesBuiltIn.map((entry) => (_jsxs("div", { className: "template-card", children: [_jsx("div", { className: "template-title", children: entry.name }), _jsx("div", { className: "muted", children: entry.description || "No description provided." }), _jsxs("div", { className: "template-meta", children: ["Tabs: ", _jsx("span", { className: "mono", children: entry.tab_count ?? "-" }), " \u00B7 Panes:", " ", _jsx("span", { className: "mono", children: entry.pane_count ?? "-" })] }), _jsxs("div", { className: "template-meta", children: ["Includes:", " ", _jsx("span", { className: "mono", children: templateIncludesLabel(entry) })] }), _jsxs("div", { className: "template-actions", children: [_jsx("button", { onClick: () => void importTemplateFromList(entry.zip_path), children: "Import" }), entry.folder_path ? (_jsx("button", { onClick: async () => {
                                                                    try {
                                                                        await openPath(entry.folder_path || entry.zip_path);
                                                                    }
                                                                    catch (e) {
                                                                        setTemplatesError(e.message);
                                                                    }
                                                                }, children: "Open folder" })) : null] })] }, entry.id))) })) : (_jsx("div", { className: "muted", children: "No built-in templates found." }))] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "section-title", children: "Your templates" }), templatesUser.length ? (_jsx("div", { className: "template-list", children: templatesUser.map((entry) => (_jsxs("div", { className: "template-card", children: [_jsx("div", { className: "template-title", children: entry.name }), _jsx("div", { className: "muted", children: entry.description || "No description provided." }), _jsxs("div", { className: "template-meta", children: ["Tabs: ", _jsx("span", { className: "mono", children: entry.tab_count ?? "-" }), " \u00B7 Panes:", " ", _jsx("span", { className: "mono", children: entry.pane_count ?? "-" })] }), _jsxs("div", { className: "template-meta", children: ["Includes:", " ", _jsx("span", { className: "mono", children: templateIncludesLabel(entry) })] }), _jsxs("div", { className: "template-actions", children: [_jsx("button", { onClick: () => void importTemplateFromList(entry.zip_path), children: "Import" }), entry.folder_path ? (_jsx("button", { onClick: async () => {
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
                return (_jsxs("div", { className: "settings-shell", children: [_jsxs("div", { className: "card settings-nav", children: [_jsx("div", { className: "section-title", children: "Settings" }), settingsTabs.map((section) => (_jsx("button", { className: `settings-link ${settingsSection === section ? "active" : ""}`, onClick: () => setSettingsSection(section), children: settingsLabels[section] }, section)))] }), _jsxs("div", { className: "settings-content", children: [settingsSection === "About" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "About" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void refreshBuildInfo(), disabled: buildInfoLoading, children: "Refresh" })] }), buildInfoError ? _jsx("div", { className: "muted", children: buildInfoError }) : null, buildInfoLoading ? _jsx("div", { className: "muted", children: "loading..." }) : null, info?.portable_ui_leakage ? (_jsxs("div", { className: "warning-banner", children: [_jsx("div", { className: "warning-title", children: "Portable UI leakage detected" }), _jsx("div", { children: "This portable build resolved the UI from a repo/dev path. Packaging should fail if this persists." })] })) : null, info ? (_jsx("div", { className: "about-table", children: aboutRows.map((row) => (_jsxs("div", { className: "about-row", children: [_jsx("span", { className: "muted", children: row.label }), _jsx("span", { className: "mono about-value", children: row.value || "-" })] }, row.label))) })) : null, _jsxs("div", { className: "about-actions", children: [_jsx("button", { onClick: () => void copyBuildInfo(), disabled: !info, children: "Copy Info" }), buildInfoCopied ? _jsx("span", { className: "muted", children: buildInfoCopied }) : null] })] })) : null, settingsSection === "Support" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Support Bundle" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void exportSupportBundle(), disabled: supportExporting, children: supportExporting ? "Exporting..." : "Export Support Bundle" })] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Safe by default. The database is excluded unless you opt in." }), _jsxs("div", { className: "support-options", children: [_jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeDb, onChange: (e) => setSupportIncludeDb(e.target.checked) }), _jsx("span", { children: "Include DB (may contain notes)" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeFullActions, onChange: (e) => setSupportIncludeFullActions(e.target.checked) }), _jsx("span", { children: "Include full actions.jsonl" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportIncludeSnapshots, onChange: (e) => setSupportIncludeSnapshots(e.target.checked) }), _jsx("span", { children: "Include snapshots" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: supportRedactUrls, onChange: (e) => setSupportRedactUrls(e.target.checked) }), _jsx("span", { children: "Redact URLs" })] })] }), supportError ? _jsx("div", { className: "muted", children: supportError }) : null, supportPath ? (_jsxs("div", { className: "support-result", children: [_jsx("span", { className: "mono support-path", children: supportPath }), _jsx("button", { onClick: () => void openSupportFolder(), children: "Open Folder" })] })) : null] })) : null, settingsSection === "Share Defaults" ? (_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Share Defaults" }), _jsx("div", { className: "spacer" }), _jsx("button", { onClick: () => void exportShareTemplate(), disabled: shareExporting, children: shareExporting ? "Exporting..." : "Export Template" })] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Export Workbench canvas state. Sensitive fields default OFF and are remembered." }), _jsxs("div", { className: "share-form", children: [_jsxs("label", { className: "share-field", children: [_jsx("span", { className: "muted", children: "Template name" }), _jsx("input", { className: "share-input", value: shareName, onChange: (e) => setShareName(e.target.value), placeholder: "Template name" })] }), _jsxs("label", { className: "share-field", children: [_jsx("span", { className: "muted", children: "Description (optional)" }), _jsx("textarea", { className: "share-textarea", value: shareDescription, onChange: (e) => setShareDescription(e.target.value), placeholder: "Short description", rows: 3 })] })] }), _jsxs("div", { className: "share-options", children: [_jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: shareIncludeUrls, onChange: (e) => requestShareToggle("include_urls", e.target.checked) }), _jsx("span", { children: "Include URLs (sanitized)" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: shareIncludeScroll, onChange: (e) => requestShareToggle("include_scroll", e.target.checked) }), _jsx("span", { children: "Include scroll restore" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: shareIncludeScreenshot, onChange: (e) => requestShareToggle("include_screenshot", e.target.checked) }), _jsx("span", { children: "Include screenshots" })] }), _jsxs("label", { className: "checkbox", children: [_jsx("input", { type: "checkbox", checked: shareIncludeMhtml, onChange: (e) => requestShareToggle("include_mhtml", e.target.checked) }), _jsx("span", { children: "Include MHTML offline preview" })] })] }), _jsxs("div", { className: "share-actions", children: [_jsx("button", { onClick: () => void pickShareFolder(), children: "Choose Folder" }), shareOutDir ? (_jsx("span", { className: "mono share-path", children: shareOutDir })) : (_jsx("span", { className: "muted", children: "Using default output folder." }))] }), shareExportError ? _jsx("div", { className: "muted", children: shareExportError }) : null, shareZipPath ? (_jsxs("div", { className: "share-result", children: [_jsx("span", { className: "mono share-path", children: shareZipPath }), _jsx("button", { onClick: () => void openShareFolder(), children: "Open Folder" }), _jsx("button", { onClick: () => void copyShareMessage(), disabled: !shareCardText, children: "Copy Share Message" })] })) : null, _jsx("div", { className: "share-divider" }), _jsxs("div", { className: "share-import", children: [_jsx("div", { className: "share-section-title", children: "Import Template" }), _jsx("button", { onClick: () => void importShareTemplate(), disabled: shareImporting, children: shareImporting ? "Importing..." : "Import Template..." }), shareImportError ? _jsx("div", { className: "muted", children: shareImportError }) : null] })] })) : null, settingsSection === "Privacy" ? (_jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "Privacy" }) }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Template exports default to privacy-safe settings. Enable URLs, scroll, screenshots, or MHTML in Share Defaults only when you intend to share them." })] })) : null, settingsSection === "Developer" ? (_jsxs("div", { className: "settings-stack", children: [_jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Developer mode" }), _jsx("div", { className: "spacer" }), developerModeForced ? (_jsx("span", { className: "muted", children: "--dev-ui" })) : null] }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Enable developer tools and diagnostics panels." }), _jsxs("label", { className: "checkbox", style: { marginTop: 12 }, children: [_jsx("input", { type: "checkbox", checked: effectiveDeveloperMode, onChange: (e) => void updateDeveloperMode(e.target.checked), disabled: developerModeForced }), _jsx("span", { children: "Developer Mode" })] }), developerModeForced ? (_jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["Forced via ", _jsx("span", { className: "mono", children: "--dev-ui" }), "."] })) : null] }), effectiveDeveloperMode ? (_jsxs(_Fragment, { children: [_jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "Offline cache" }) }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Max MHTML size in MB. Larger pages store screenshots only." }), _jsxs("div", { className: "field-row", style: { marginTop: 10 }, children: [_jsx("input", { type: "number", min: 1, value: offlineCacheMaxMbDraft, onChange: (e) => setOfflineCacheMaxMbDraft(e.target.value) }), _jsx("button", { onClick: () => {
                                                                        const parsed = parseInt(offlineCacheMaxMbDraft, 10);
                                                                        if (Number.isFinite(parsed)) {
                                                                            void updateOfflineCacheMaxMb(parsed);
                                                                        }
                                                                    }, children: "Apply" })] })] }), _jsxs("div", { className: "card", children: [_jsxs("div", { className: "workspace-header", children: [_jsx("div", { children: "Developer controls" }), _jsx("div", { className: "spacer" }), developerModeForced ? (_jsx("span", { className: "muted", children: "--dev-ui" })) : null] }), _jsxs("div", { className: "dev-actions", children: [_jsxs("label", { className: "field", children: [_jsx("span", { className: "muted", children: "Open URL" }), _jsxs("div", { className: "field-row", children: [_jsx("input", { value: url, onChange: (e) => setUrl(e.target.value), placeholder: "https://example.com" }), _jsx("button", { onClick: () => openUrl(url), disabled: !url.trim(), children: "Open URL" })] })] }), _jsxs("div", { className: "dev-buttons", children: [_jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v1"), children: "Demo v1" }), _jsx("button", { onClick: () => openUrl("http://localhost:5174/?v=v2"), children: "Demo v2" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v1"), children: "Run Adapter v1" }), _jsx("button", { onClick: () => runAdapter("http://localhost:5174/?v=v2"), children: "Run Adapter v2" }), _jsxs("button", { onClick: async () => {
                                                                                const next = !safeOverride;
                                                                                await nativeCall("setSafeModeOverride", { enabled: next });
                                                                                setSafeOverride(next);
                                                                            }, children: ["SAFE override: ", safeOverride ? "ON" : "OFF"] })] })] })] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "Adapter run" }) }), adapterRunJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: adapterRunJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Run an adapter to see output." }))] }), rebuild ? (_jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "REBUILD wizard" }), _jsx("input", { style: { flex: 1 }, value: rebuildFilter, onChange: (e) => setRebuildFilter(e.target.value), placeholder: "filter candidates" })] }), _jsxs("div", { className: "muted", style: { marginTop: 6 }, children: ["element: ", _jsx("span", { className: "mono", children: rebuild.element_name }), " \u00B7 reason: ", _jsx("span", { className: "mono", children: rebuild.reason })] }), reasonDetail ? (_jsxs("div", { className: "muted", style: {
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
                                                                return rebuildFilter
                                                                    ? text.includes(rebuildFilter.toLowerCase())
                                                                    : true;
                                                            })
                                                                .slice(0, 50)
                                                                .map((c, idx) => (_jsxs("button", { onClick: () => applyRebuildChoice(c), children: [c.role, " - ", c.name] }, `${c.element_id ?? idx}`))) }), rebuildCandidates.length > 50 ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "showing first 50 candidates" })) : null] })) : null, _jsxs("div", { className: "card", children: [_jsxs("div", { style: { display: "flex", gap: 8, alignItems: "center" }, children: [_jsx("div", { children: "ActionLog tail" }), _jsx("input", { style: { flex: 1 }, value: logFilter, onChange: (e) => setLogFilter(e.target.value), placeholder: "filter substring (optional)" })] }), logsJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: logsJson })) : (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "waiting..." }))] }), _jsxs("div", { className: "card", children: [_jsx("div", { className: "workspace-header", children: _jsx("div", { children: "WebPanel snapshot" }) }), _jsxs("div", { style: { display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }, children: [_jsx("button", { onClick: async () => {
                                                                        const r = await nativeCall("getSnapshot");
                                                                        setSnapshotJson(JSON.stringify(r, null, 2));
                                                                    }, children: "getSnapshot" }), _jsx("button", { onClick: async () => {
                                                                        const r = await nativeCall("listInteractables");
                                                                        setInteractablesJson(JSON.stringify(r, null, 2));
                                                                    }, children: "listInteractables" })] }), snapshotJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: snapshotJson })) : null, interactablesJson ? (_jsx("pre", { className: "mono", style: { marginTop: 10, whiteSpace: "pre-wrap" }, children: interactablesJson })) : null] })] })) : null] })) : null] })] }));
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
            if (!activeWorkspaceId) {
                throw new Error("Select a workspace to export.");
            }
            const params = {
                workspace_id: activeWorkspaceId,
                name: shareName,
                description: shareDescription,
                include_urls: shareIncludeUrls,
                include_scroll: shareIncludeScroll,
                include_screenshot: shareIncludeScreenshot,
                include_mhtml: shareIncludeMhtml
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
        setShareImportBanner("Imported template into a new workspace. Privacy defaults were respected.");
        if (resp.workspace_id) {
            await nativeCall("workspace.switch", { workspace_id: resp.workspace_id });
            await loadWorkbenchState();
            setActiveSection("Workbench");
        }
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
    async function updateOfflineCacheMaxMb(nextValue) {
        const prev = offlineCacheMaxMb;
        const sanitized = Math.max(1, nextValue);
        setOfflineCacheMaxMb(sanitized);
        setOfflineCacheMaxMbDraft(String(sanitized));
        try {
            await nativeCall("app.setUiSettings", {
                offline_cache_max_mhtml_mb: sanitized
            });
        }
        catch {
            setOfflineCacheMaxMb(prev);
            setOfflineCacheMaxMbDraft(String(prev));
        }
    }
    function currentShareDefaults() {
        return {
            include_urls: shareIncludeUrls,
            include_scroll: shareIncludeScroll,
            include_screenshot: shareIncludeScreenshot,
            include_mhtml: shareIncludeMhtml
        };
    }
    async function applyShareDefaults(next) {
        const prev = currentShareDefaults();
        setShareIncludeUrls(next.include_urls);
        setShareIncludeScroll(next.include_scroll);
        setShareIncludeScreenshot(next.include_screenshot);
        setShareIncludeMhtml(next.include_mhtml);
        try {
            await nativeCall("app.setUiSettings", { share_defaults: next });
        }
        catch {
            setShareIncludeUrls(prev.include_urls);
            setShareIncludeScroll(prev.include_scroll);
            setShareIncludeScreenshot(prev.include_screenshot);
            setShareIncludeMhtml(prev.include_mhtml);
        }
    }
    async function updateShareSensitiveAck(next) {
        const prev = shareSensitivePromptAck;
        setShareSensitivePromptAck(next);
        try {
            await nativeCall("app.setUiSettings", { share_sensitive_prompt_ack: next });
        }
        catch {
            setShareSensitivePromptAck(prev);
        }
    }
    function requestShareToggle(key, value) {
        if (value && !shareSensitivePromptAck) {
            setSharePendingToggle({ key, value });
            setShareSensitivePromptOpen(true);
            return;
        }
        const next = { ...currentShareDefaults(), [key]: value };
        void applyShareDefaults(next);
    }
    async function confirmShareSensitivePrompt(confirmed) {
        const pending = sharePendingToggle;
        setSharePendingToggle(null);
        setShareSensitivePromptOpen(false);
        if (!confirmed || !pending) {
            setShareSensitivePromptDontAsk(false);
            return;
        }
        const next = { ...currentShareDefaults(), [pending.key]: pending.value };
        await applyShareDefaults(next);
        if (shareSensitivePromptDontAsk) {
            await updateShareSensitiveAck(true);
        }
        setShareSensitivePromptDontAsk(false);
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
    async function openUrlFromExternal(nextUrl) {
        const url = nextUrl.trim();
        if (!url)
            return;
        setLiveError("");
        try {
            let workspaceId = activeWorkspaceId;
            if (!workspaceId) {
                const resp = await nativeCall("workspace.create", {
                    name: "New workspace",
                    set_default: workspaces.length === 0
                });
                workspaceId = resp.workspace.workspace_id;
                await nativeCall("workspace.switch", { workspace_id: workspaceId });
            }
            if (!workspaceId)
                return;
            let tabId = activeTabId;
            if (!tabId) {
                const resp = await nativeCall("tab.create", {
                    workspace_id: workspaceId,
                    title_last: "New tab",
                    url_last: url,
                    color: pickTabColor(),
                    resume_state: "unloaded"
                });
                tabId = resp.tab.tab_id;
            }
            else {
                await nativeCall("tab.update", { tab_id: tabId, url_last: url });
            }
            if (!tabId)
                return;
            await nativeCall("tab.setActive", { workspace_id: workspaceId, tab_id: tabId });
            let paneId = workbenchPanes.find((pane) => pane.tab_id === tabId)?.pane_id;
            if (!paneId) {
                let x = 40;
                let y = 40;
                if (canvasRef.current) {
                    const bounds = canvasRef.current.getBoundingClientRect();
                    const width = 420;
                    const height = 280;
                    x = Math.max(0, (bounds.width - width) * 0.5);
                    y = Math.max(0, (bounds.height - height) * 0.2);
                }
                const resp = await nativeCall("pane.create", {
                    workspace_id: workspaceId,
                    tab_id: tabId,
                    x,
                    y,
                    w: 420,
                    h: 280,
                    is_focused: true
                });
                paneId = resp.pane.pane_id;
            }
            else {
                await nativeCall("pane.focus", { workspace_id: workspaceId, pane_id: paneId });
            }
            await loadWorkbenchState();
            setActiveSection("Workbench");
            await sleep(120);
            if (paneId) {
                const pane = { pane_id: paneId, tab_id: tabId };
                await attachLive(pane);
                await callLive("live.navigate", { url }, { timeoutMs: 5000, silent: true });
                await refreshLiveState({ silent: true });
            }
        }
        catch (e) {
            setLiveError(e.message);
        }
    }
    function sleep(ms) {
        return new Promise((resolve) => window.setTimeout(resolve, ms));
    }
    class OpCancelledError extends Error {
        constructor() {
            super("Operation cancelled");
            this.name = "OpCancelledError";
        }
    }
    class OpTimedOutError extends Error {
        opId;
        lastStatus;
        constructor(opId, lastStatus, msg) {
            super(msg || `Operation timed out (op_id=${opId})`);
            this.name = "OpTimedOutError";
            this.opId = opId;
            this.lastStatus = lastStatus;
        }
    }
    async function copyDiagnostics(kind, payload) {
        // Best-effort diagnostics that work even when DevTools is gated.
        let tail = null;
        try {
            tail = await nativeCall("tailLogs", {
                max_lines: 250,
                filter: kind === "freeze" ? "Freeze" : kind === "reindex" ? "Reindex" : "OfflineCache"
            });
        }
        catch {
            // ignore
        }
        const diag = {
            kind,
            ts: new Date().toISOString(),
            payload,
            tailLogs: tail
        };
        await navigator.clipboard.writeText(JSON.stringify(diag, null, 2));
    }
    async function waitForOp(opId, onUpdate, opts) {
        const timeoutMs = opts?.timeoutMs ?? 30_000;
        const pollMs = opts?.pollMs ?? 250;
        const shouldAbort = opts?.shouldAbort;
        const deadline = Date.now() + timeoutMs;
        let last = null;
        while (Date.now() < deadline) {
            if (shouldAbort && shouldAbort()) {
                throw new OpCancelledError();
            }
            const st = await nativeCall("workspace.getOpStatus", { op_id: opId });
            last = st;
            onUpdate(st);
            if (st.state === "success" || st.state === "failed") {
                return st;
            }
            await sleep(pollMs);
        }
        throw new OpTimedOutError(opId, last);
    }
    async function startOfflineCache(tab, reason, opts) {
        if (!activeWorkspaceId || !tab.tab_id)
            return null;
        if (!liveState.attached || liveState.tab_id !== tab.tab_id) {
            setLiveError("Load Live to cache this tab for offline use.");
            return null;
        }
        if (offlineCacheState?.state === "running") {
            setLiveError("Offline cache already running.");
            return null;
        }
        const runToken = ++offlineCacheRunRef.current;
        let opId = "";
        setOfflineCacheState({
            op_id: "",
            tab_id: tab.tab_id,
            reason,
            state: "running",
            status: null
        });
        try {
            const start = await nativeCall("offline.cacheNow", {
                workspace_id: activeWorkspaceId,
                tab_id: tab.tab_id,
                url: liveState.url || tab.url_last || "",
                reason,
                max_mhtml_mb: offlineCacheMaxMb,
                capture_scroll: true,
                capture_mhtml: true,
                capture_screenshot: true
            });
            opId = start.op_id;
            setOfflineCacheState((prev) => prev ? { ...prev, op_id: start.op_id } : prev);
            const final = await waitForOp(start.op_id, (st) => {
                if (offlineCacheRunRef.current === runToken) {
                    setOfflineCacheState((prev) => (prev ? { ...prev, status: st } : prev));
                }
            }, {
                timeoutMs: opts?.timeoutMs ?? 30_000,
                pollMs: 300,
                shouldAbort: () => offlineCacheRunRef.current !== runToken
            });
            if (final.state !== "success") {
                const msg = final.error || final.message || "Offline cache failed";
                setOfflineCacheState((prev) => prev ? { ...prev, state: "failed", error: msg, status: final } : prev);
                return final;
            }
            setOfflineCacheState((prev) => prev ? { ...prev, state: "success", status: final } : prev);
            return final;
        }
        catch (e) {
            if (e instanceof OpCancelledError) {
                setOfflineCacheState((prev) => prev ? { ...prev, state: "canceled", error: "Offline cache canceled" } : prev);
            }
            else if (e instanceof OpTimedOutError) {
                setOfflineCacheState((prev) => prev ? { ...prev, state: "timeout", error: "Offline cache timed out" } : prev);
            }
            else {
                setOfflineCacheState((prev) => prev ? { ...prev, state: "failed", error: e.message } : prev);
            }
            return null;
        }
        finally {
            if (opId) {
                await loadWorkbenchState();
            }
        }
    }
    async function cancelOfflineCache() {
        if (!offlineCacheState?.op_id)
            return;
        offlineCacheRunRef.current++;
        try {
            await nativeCall("offline.cancel", { op_id: offlineCacheState.op_id });
        }
        catch {
            // ignore
        }
        setOfflineCacheState((prev) => prev ? { ...prev, state: "canceled", error: "Offline cache canceled" } : prev);
    }
    async function maybeCacheLiveTab(reason) {
        if (!liveState.attached || !liveState.tab_id)
            return;
        const tab = workbenchTabs.find((row) => row.tab_id === liveState.tab_id);
        if (!tab)
            return;
        try {
            await startOfflineCache(tab, reason);
        }
        catch {
            // handled in startOfflineCache
        }
    }
    const freezeRunRef = React.useRef(0);
    const [freezeTimedOut, setFreezeTimedOut] = useState(false);
    const [freezeLastOpId, setFreezeLastOpId] = useState("");
    function cancelFreezeModal() {
        // Never hard-lock the UI: allow closing at any time.
        freezeRunRef.current++;
        setSnapshotBusy(false);
        setSnapshotModalOpen(false);
        setSnapshotNote("");
    }
    async function createSnapshot() {
        const runToken = ++freezeRunRef.current;
        setSnapshotBusy(true);
        setSnapshotError("");
        setFreezeOp(null);
        setFreezeTimedOut(false);
        setFreezeLastOpId("");
        try {
            const start = await nativeCall("workspace.freezeNow", snapshotNote ? { note: snapshotNote } : {});
            setFreezeLastOpId(start.op_id);
            const final = await waitForOp(start.op_id, (st) => {
                if (freezeRunRef.current === runToken) {
                    setFreezeOp(st);
                }
            }, {
                timeoutMs: 30_000,
                pollMs: 250,
                shouldAbort: () => freezeRunRef.current !== runToken
            });
            if (final.state !== "success") {
                const msg = final.error || final.message || "Freeze failed";
                throw new Error(msg);
            }
            const snapId = final.details?.snapshot_id ?? "";
            if (snapId) {
                setSnapshotLastId(snapId);
            }
            await refreshSnapshots();
            if (freezeRunRef.current === runToken) {
                setSnapshotModalOpen(false);
                setSnapshotNote("");
            }
        }
        catch (e) {
            if (e instanceof OpCancelledError) {
                // user closed the modal; do not show as error
            }
            else if (e instanceof OpTimedOutError) {
                setFreezeTimedOut(true);
                setSnapshotError("Freeze is taking longer than expected. You can close this dialog, retry, or copy diagnostics.");
            }
            else {
                setSnapshotError(e.message);
            }
        }
        finally {
            if (freezeRunRef.current === runToken) {
                setSnapshotBusy(false);
            }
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
        const runToken = ++reindexRunRef.current;
        setWorkspaceError("");
        setReindexOp(null);
        setReindexTimedOut(false);
        setReindexLastOpId("");
        setReindexBusy(true);
        try {
            const start = await nativeCall("workspace.reindexLogs", {
                from_beginning: reindexFromBeginning
            });
            setReindexLastOpId(start.op_id);
            const final = await waitForOp(start.op_id, (st) => {
                if (reindexRunRef.current === runToken) {
                    setReindexOp(st);
                }
            }, {
                timeoutMs: 30_000,
                pollMs: 250,
                shouldAbort: () => reindexRunRef.current !== runToken
            });
            if (final.state !== "success") {
                const msg = final.error || final.message || "Reindex failed";
                throw new Error(msg);
            }
        }
        catch (e) {
            if (e instanceof OpTimedOutError) {
                setReindexTimedOut(true);
                setWorkspaceError("Reindex is taking longer than expected. You can keep using the app, retry, or copy diagnostics.");
            }
            else if (e instanceof OpCancelledError) {
                // ignore
            }
            else {
                setWorkspaceError(e.message);
            }
        }
        finally {
            if (reindexRunRef.current === runToken) {
                setReindexBusy(false);
            }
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
    const contentClassName = activeSection === "Workbench" ? "content workbench-content" : "content";
    return (_jsxs("div", { className: "app", children: [_jsxs("div", { className: "app-shell", children: [_jsxs("aside", { className: "sidebar", children: [_jsxs("div", { className: "sidebar-header", children: [_jsxs("div", { className: "brand", children: [_jsx("div", { className: "brand-title", children: "Integritellent" }), _jsx("div", { className: "brand-subtitle", children: "Public v0" })] }), effectiveDeveloperMode ? _jsx("span", { className: "dev-pill", children: "Developer" }) : null] }), _jsxs("div", { className: "sidebar-block workspace-switcher", children: [_jsxs("div", { className: "sidebar-block-header", children: [_jsx("div", { className: "sidebar-title", children: "Workspaces" }), _jsx("button", { className: "mini-button", onClick: () => void createWorkspace(), disabled: workspaceCreating, children: workspaceCreating ? "..." : "New" })] }), _jsx("input", { value: workspaceSearch, onChange: (e) => setWorkspaceSearch(e.target.value), placeholder: "Search workspaces" }), _jsxs("div", { className: "workspace-list", children: [filteredWorkspaces.map((workspace) => {
                                                const isActive = workspace.workspace_id === activeWorkspaceId;
                                                const lastOpened = workspace.last_opened_at_ms
                                                    ? formatTs(workspace.last_opened_at_ms)
                                                    : "";
                                                return (_jsxs("div", { className: `workspace-item ${isActive ? "active" : ""}`, children: [_jsxs("button", { className: "workspace-select", onClick: () => void switchWorkspace(workspace.workspace_id), children: [_jsx("span", { className: "workspace-name", children: workspace.name }), workspace.is_default ? (_jsx("span", { className: "workspace-badge", children: "Default" })) : null] }), _jsx("div", { className: "workspace-meta muted", children: lastOpened ? `Opened ${lastOpened}` : "Not opened yet" }), _jsxs("div", { className: "workspace-actions", children: [_jsx("button", { onClick: () => void renameWorkspace(workspace), children: "Rename" }), _jsx("button", { onClick: () => void copyWorkspace(workspace), children: "Copy" }), _jsx("button", { onClick: () => void setDefaultWorkspace(workspace.workspace_id), disabled: workspace.is_default, children: "Set default" }), _jsx("button", { onClick: () => void deleteWorkspace(workspace), children: "Delete" })] })] }, workspace.workspace_id));
                                            }), !filteredWorkspaces.length ? (_jsx("div", { className: "muted", style: { marginTop: 8 }, children: "No workspaces yet." })) : null] }), workspaceActionError ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: workspaceActionError })) : null] }), _jsxs("div", { className: "sidebar-section", children: [_jsxs("button", { className: "sidebar-section-header", onClick: () => toggleSidebarSection("workbench"), children: [_jsx("span", { children: "Workbench" }), _jsx("span", { className: `chevron ${sidebarSectionsOpen.workbench ? "open" : ""}`, children: ">" })] }), sidebarSectionsOpen.workbench ? (_jsx("div", { className: "sidebar-section-body", children: _jsx("button", { className: `sidebar-link ${activeSection === "Workbench" ? "active" : ""}`, onClick: () => setActiveSection("Workbench"), children: "Open Workbench" }) })) : null] }), _jsxs("div", { className: "sidebar-section", children: [_jsxs("button", { className: "sidebar-section-header", onClick: () => toggleSidebarSection("tabs"), children: [_jsx("span", { children: "Tabs" }), _jsx("span", { className: `chevron ${sidebarSectionsOpen.tabs ? "open" : ""}`, children: ">" })] }), sidebarSectionsOpen.tabs ? (_jsxs("div", { className: "sidebar-section-body", children: [_jsx("button", { className: "sidebar-link", onClick: () => void createWorkbenchTab(), disabled: !activeWorkspaceId, children: "New tab" }), _jsxs("div", { className: "tab-list", children: [sortedWorkbenchTabs.map((tab) => {
                                                        const resumeState = getEffectiveResumeState(tab);
                                                        const isLiveTab = liveState.attached && liveState.tab_id === tab.tab_id;
                                                        const showUnloaded = resumeState === "unloaded" && !isLiveTab;
                                                        const showOfflineReady = resumeState === "offline_ready" && !isLiveTab;
                                                        const showOfflineUnavailable = resumeState === "offline_unavailable" && !isLiveTab;
                                                        return (_jsxs("div", { className: `tab-row ${activeTabId === tab.tab_id ? "active" : ""} ${isLiveTab ? "live" : ""} ${tabDropTargetId === tab.tab_id ? "drop-target" : ""}`, draggable: true, onDragStart: (event) => handleTabDragStart(tab.tab_id, event), onDragOver: (event) => handleTabDragOver(tab.tab_id, event), onDrop: (event) => void handleTabDrop(tab.tab_id, event), onDragEnd: handleTabDragEnd, onClick: () => void selectTab(tab.tab_id), children: [_jsx("span", { className: "tab-color", style: { background: tab.color || "#94a3b8" } }), _jsx("span", { className: "tab-title", children: tab.title_last || "Untitled tab" }), showUnloaded ? _jsx("span", { className: "status-dot unloaded" }) : null, !showUnloaded && showOfflineReady ? (_jsx("span", { className: "status-dot offline" })) : null, showOfflineUnavailable ? (_jsx("span", { className: "status-dot unavailable" })) : null, _jsx("button", { className: "tab-close", onClick: (event) => {
                                                                        event.stopPropagation();
                                                                        void deleteTab(tab.tab_id);
                                                                    }, children: "x" })] }, tab.tab_id));
                                                    }), !sortedWorkbenchTabs.length ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: "No tabs yet." })) : null] })] })) : null] }), _jsxs("div", { className: "sidebar-section", children: [_jsxs("button", { className: "sidebar-section-header", onClick: () => toggleSidebarSection("timeline"), children: [_jsx("span", { children: "Snapshots / Timeline" }), _jsx("span", { className: `chevron ${sidebarSectionsOpen.timeline ? "open" : ""}`, children: ">" })] }), sidebarSectionsOpen.timeline ? (_jsxs("div", { className: "sidebar-section-body", children: [_jsx("button", { className: `sidebar-link ${activeSection === "Timeline" ? "active" : ""}`, onClick: () => setActiveSection("Timeline"), children: "Open timeline" }), snapshotLastId ? (_jsxs("div", { className: "muted sidebar-meta", children: ["Last snapshot: ", shortText(snapshotLastId, 12)] })) : null] })) : null] }), _jsxs("div", { className: "sidebar-section", children: [_jsxs("button", { className: "sidebar-section-header", onClick: () => toggleSidebarSection("templates"), children: [_jsx("span", { children: "Templates" }), _jsx("span", { className: `chevron ${sidebarSectionsOpen.templates ? "open" : ""}`, children: ">" })] }), sidebarSectionsOpen.templates ? (_jsx("div", { className: "sidebar-section-body", children: _jsx("button", { className: `sidebar-link ${activeSection === "Templates" ? "active" : ""}`, onClick: () => setActiveSection("Templates"), children: "Open templates" }) })) : null] }), effectiveDeveloperMode ? (_jsxs("div", { className: "sidebar-section", children: [_jsxs("button", { className: "sidebar-section-header", onClick: () => setActiveSection("Workspace"), children: [_jsx("span", { children: "Workspace Data" }), _jsx("span", { className: "chevron open", children: ">" })] }), _jsx("div", { className: "sidebar-section-body", children: _jsx("button", { className: `sidebar-link ${activeSection === "Workspace" ? "active" : ""}`, onClick: () => setActiveSection("Workspace"), children: "Open workspace data" }) })] })) : null, _jsxs("div", { className: "sidebar-footer", children: [_jsx("div", { className: "section-title", children: "Settings" }), settingsTabs.map((section) => (_jsx("button", { className: `sidebar-link ${activeSection === "Settings" && settingsSection === section
                                            ? "active"
                                            : ""}`, onClick: () => {
                                            setActiveSection("Settings");
                                            setSettingsSection(section);
                                        }, children: settingsLabels[section] }, section)))] })] }), _jsxs("div", { className: "main", children: [_jsxs("div", { className: "topbar", children: [_jsxs("div", { className: "tabstrip", children: [_jsx("button", { className: "tabstrip-new", onClick: () => void createWorkbenchTab(), disabled: !activeWorkspaceId, children: "+" }), _jsxs("div", { className: "tabstrip-list", children: [sortedWorkbenchTabs.map((tab) => {
                                                        const resumeState = getEffectiveResumeState(tab);
                                                        const isLiveTab = liveState.attached && liveState.tab_id === tab.tab_id;
                                                        const showUnloaded = resumeState === "unloaded" && !isLiveTab;
                                                        const showOfflineReady = resumeState === "offline_ready" && !isLiveTab;
                                                        const showOfflineUnavailable = resumeState === "offline_unavailable" && !isLiveTab;
                                                        return (_jsxs("div", { className: `tabstrip-item ${activeTabId === tab.tab_id ? "active" : ""} ${isLiveTab ? "live" : ""} ${tabDropTargetId === tab.tab_id ? "drop-target" : ""}`, draggable: true, onDragStart: (event) => handleTabDragStart(tab.tab_id, event), onDragOver: (event) => handleTabDragOver(tab.tab_id, event), onDrop: (event) => void handleTabDrop(tab.tab_id, event), onDragEnd: handleTabDragEnd, onClick: () => void selectTab(tab.tab_id), children: [_jsx("span", { className: "tab-color", style: { background: tab.color || "#94a3b8" } }), _jsx("span", { className: "tab-title", children: tab.title_last || "Untitled" }), showUnloaded ? _jsx("span", { className: "status-dot unloaded" }) : null, !showUnloaded && showOfflineReady ? (_jsx("span", { className: "status-dot offline" })) : null, showOfflineUnavailable ? (_jsx("span", { className: "status-dot unavailable" })) : null, _jsx("button", { className: "tab-close", onClick: (event) => {
                                                                        event.stopPropagation();
                                                                        void deleteTab(tab.tab_id);
                                                                    }, children: "x" })] }, tab.tab_id));
                                                    }), !sortedWorkbenchTabs.length ? (_jsx("div", { className: "tabstrip-empty", children: "No tabs" })) : null] })] }), _jsxs("div", { className: "address-bar", children: [_jsxs("div", { className: "nav-controls", children: [_jsx("button", { onClick: () => void callLive("live.back", {}, { timeoutMs: 2000 }), disabled: !liveAttachedToActive || !liveState.can_back, children: "Back" }), _jsx("button", { onClick: () => void callLive("live.forward", {}, { timeoutMs: 2000 }), disabled: !liveAttachedToActive || !liveState.can_forward, children: "Forward" }), _jsx("button", { onClick: () => void callLive("live.reload", {}, { timeoutMs: 2000 }), disabled: !liveAttachedToActive, children: "Reload" }), _jsx("button", { onClick: () => void callLive("live.stop", {}, { timeoutMs: 2000 }), disabled: !liveAttachedToActive || !liveState.loading, children: "Stop" })] }), _jsx("input", { value: addressValue, onChange: (event) => setAddressValue(event.target.value), onFocus: () => {
                                                    // Address bar draft/committed separation: mark as editing to prevent poll overwrite
                                                    setAddressBarEditing(true);
                                                    addressBarEditingRef.current = true;
                                                    console.debug("ui:addressbar:focus editing=true");
                                                }, onBlur: () => {
                                                    // Clear editing state on blur; next poll will sync committed value
                                                    setAddressBarEditing(false);
                                                    addressBarEditingRef.current = false;
                                                    console.debug("ui:addressbar:blur editing=false");
                                                }, onKeyDown: (event) => {
                                                    if (event.key === "Enter") {
                                                        void commitAddress();
                                                    }
                                                }, placeholder: "Search or enter URL", disabled: !activeTabId || activePaneIsOfflinePreview }), _jsx("button", { className: "button primary", onClick: () => void commitAddress(), disabled: !activeTabId || activePaneIsOfflinePreview, children: "Set" }), liveAttachedToActive ? (_jsx("button", { onClick: () => void detachLive(), children: "Unload" })) : (_jsx("button", { onClick: () => (activePaneForLive ? void attachLive(activePaneForLive) : null), disabled: !activePaneForLive || !activeTabId, title: !activeTabId
                                                    ? "No tab selected. Create or select a tab first."
                                                    : !activePaneForLive
                                                        ? "No pane available. Drag a tab into the canvas or create a new tab."
                                                        : undefined, children: "Load Live" }))] })] }), _jsx("div", { className: contentClassName, children: tabContent })] })] }), snapshotModalOpen ? (_jsx("div", { className: "modal-backdrop", children: _jsxs("div", { className: "modal", children: [_jsx("div", { className: "modal-title", children: "Freeze Snapshot" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "Optional note to help identify this snapshot later." }), freezeOp ? (_jsx("div", { className: "muted", style: { marginTop: 6 }, children: _jsxs("div", { children: ["Status: ", _jsx("span", { className: "mono", children: freezeOp.state }), freezeOp.message ? ` · ${freezeOp.message}` : ""] }) })) : null, _jsx("textarea", { className: "modal-textarea", placeholder: "Note (optional)", value: snapshotNote, onChange: (e) => setSnapshotNote(e.target.value) }), _jsxs("div", { className: "modal-actions", children: [_jsx("button", { onClick: cancelFreezeModal, children: "Cancel" }), _jsx("button", { onClick: () => void createSnapshot(), disabled: snapshotBusy, children: snapshotBusy ? "Freezing..." : "Freeze" })] }), snapshotError ? (_jsxs("div", { className: "muted", style: { marginTop: 8 }, children: [_jsx("div", { children: snapshotError }), _jsxs("div", { style: { marginTop: 6 }, children: [_jsx("button", { onClick: () => void copyDiagnostics("freeze", {
                                                op_id: freezeLastOpId,
                                                note_len: snapshotNote.length,
                                                timed_out: freezeTimedOut,
                                                status: freezeOp
                                            }), children: "Copy diagnostics" }), freezeTimedOut ? (_jsx("button", { style: { marginLeft: 8 }, onClick: () => void createSnapshot(), children: "Retry" })) : null] })] })) : null] }) })) : null, shareSensitivePromptOpen ? (_jsx("div", { className: "modal-backdrop", children: _jsxs("div", { className: "modal", children: [_jsx("div", { className: "modal-title", children: "Include sensitive data?" }), _jsx("div", { className: "muted", style: { marginTop: 6 }, children: "You are about to include URLs, scroll, screenshots, or MHTML in a template. Share only with trusted recipients." }), _jsxs("label", { className: "checkbox", style: { marginTop: 12 }, children: [_jsx("input", { type: "checkbox", checked: shareSensitivePromptDontAsk, onChange: (e) => setShareSensitivePromptDontAsk(e.target.checked) }), _jsx("span", { children: "Don't ask again" })] }), _jsxs("div", { className: "modal-actions", children: [_jsx("button", { onClick: () => void confirmShareSensitivePrompt(false), children: "Cancel" }), _jsx("button", { onClick: () => void confirmShareSensitivePrompt(true), children: "Enable" })] })] }) })) : null] }));
}
