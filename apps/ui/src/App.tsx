import React, { useEffect, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";

type TabKey = "Home" | "Workspace" | "Timeline" | "Templates" | "Settings";

const baseTabs: TabKey[] = ["Home", "Workspace", "Timeline", "Templates", "Settings"];

type ViewCursor = { updated_at: number; id: string };
type EventCursor = { ts_ms: number; event_id: string };

type SchemaRow = {
  schema_id: string;
  name: string | null;
  schema_json: string;
};

type ViewRow = {
  view_id: string;
  schema_id: string;
  name: string | null;
  view_type: string;
  view_json: string;
};

type PropertyValue = { value_type: string; value_json: string };
type Block = {
  id: string;
  type: string;
  parent_id: string | null;
  created_at_ms: number;
  updated_at_ms: number;
};
type BlockWithProperties = { block: Block; properties: Record<string, PropertyValue> };
type BlockDetailResponse = {
  ok: boolean;
  block: Block;
  properties: Record<string, PropertyValue>;
  updated_at: number;
};

type LogEventRow = {
  event_id: string;
  source: string;
  file_path: string;
  file_offset: number;
  byte_len: number;
  payload_hash: string;
  ts_ms: number;
  event_type: string;
  run_id: string | null;
  event_seq: number | null;
  summary: string | null;
};

type QueryViewRow = {
  block_id: string;
  updated_at: number;
  values: Record<string, any>;
};

type ListSchemasResponse = {
  ok: boolean;
  rows: SchemaRow[];
};

type ListViewsResponse = {
  ok: boolean;
  rows: ViewRow[];
};

type QueryViewResponse = {
  ok: boolean;
  schema_id: string;
  columns: string[];
  rows: QueryViewRow[];
  next_cursor?: ViewCursor | null;
};

type RunDetailResponse = {
  ok: boolean;
  run: BlockWithProperties;
  rebuilds: BlockWithProperties[];
  events: LogEventRow[];
  events_next_cursor?: EventCursor | null;
};

type LogEventPayloadResponse = {
  ok: boolean;
  meta: LogEventRow;
  payload: any;
};

type IndexerStatusResponse = {
  ok: boolean;
  state: string;
  last_index_time: number;
  last_offset: number;
  last_error: string;
};

type OpStatusResponse = {
  ok: boolean;
  op_id: string;
  kind: string;
  state: "pending" | "running" | "success" | "failed" | string;
  started_at_ms: number;
  updated_at_ms: number;
  ended_at_ms: number;
  message?: string;
  details?: any;
  error_code?: number;
  error?: string;
};

type PickPathResponse = { ok: boolean; path?: string; canceled?: boolean };

type ShareExportResponse = {
  ok: boolean;
  output_dir?: string;
  zip_path?: string;
  readme_path?: string;
  share_card_path?: string;
  share_card_text?: string;
  entry_page_id?: string;
};

type ShareImportResponse = {
  ok: boolean;
  workspace_dir?: string;
  active_workspace_dir?: string;
  entry_page_id?: string;
  opened_entry_page_id?: string;
};

type BuildInfoResponse = {
  ok: boolean;
  version?: string;
  app_version: string;
  commit: string;
  build_timestamp_utc: string;
  build_config: string;
  cef_version: string;
  db_schema_version: number;
  appdata_root?: string;
  ui_root?: string;
  templates_dir?: string;
  portable_ui_leakage?: boolean;
  migrations_applied?: { version: number; applied_at_ms: number }[];
  paths?: {
    workspace_root?: string;
    workspace_db?: string;
    logs_dir?: string;
  };
};

type SettingsSection = "About" | "Support" | "Share" | "Advanced" | "Developer";

type UiSettingsResponse = {
  ok: boolean;
  developer_mode?: boolean;
  dev_ui_forced?: boolean;
};

type TemplateEntry = {
  id: string;
  name: string;
  description?: string;
  entry_page_id?: string;
  zip_path: string;
  folder_path?: string;
  readme_path?: string;
  share_card_path?: string;
  source: "built_in" | "user";
};

type TemplateListResponse = {
  ok: boolean;
  built_in?: TemplateEntry[];
  user?: TemplateEntry[];
};

type SchemaJson = {
  schema_id?: string;
  block_type?: string;
  title_key?: string;
  properties?: Record<string, { type?: string }>;
};

function parseValueJson(valueJson?: string) {
  if (!valueJson) return null;
  try {
    return JSON.parse(valueJson);
  } catch {
    return null;
  }
}

function propString(props: Record<string, PropertyValue>, key: string) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  return typeof parsed === "string" ? parsed : "";
}

function propNumber(props: Record<string, PropertyValue>, key: string) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  return typeof parsed === "number" ? parsed : null;
}

function formatTs(ms?: number | null) {
  if (!ms) return "";
  const d = new Date(ms);
  return d.toLocaleString();
}

function shortText(value: string, max = 32) {
  if (value.length <= max) return value;
  return `${value.slice(0, max - 3)}...`;
}

function parseSchemaJson(raw?: string): SchemaJson | null {
  if (!raw) return null;
  try {
    return JSON.parse(raw) as SchemaJson;
  } catch {
    return null;
  }
}

function columnLabel(key: string) {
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
] as const;

function formatPreviewValue(key: string, props: Record<string, PropertyValue>) {
  const raw = props[key]?.value_json;
  const parsed = parseValueJson(raw);
  if (parsed === null || parsed === undefined) return null;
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

function buildPreviewEntries(props: Record<string, PropertyValue>) {
  const entries: { key: string; label: string; value: string }[] = [];
  for (const key of systemPreviewKeys) {
    const value = formatPreviewValue(key, props);
    if (value === null) continue;
    entries.push({ key, label: columnLabel(key), value });
  }
  return entries;
}

function formatViewValue(value: any, valueType?: string) {
  if (value === null || value === undefined) return "-";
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

function makeTextProp(value: string): PropertyValue {
  return { value_type: "text", value_json: JSON.stringify(value ?? "") };
}

function buildAboutText(info?: BuildInfoResponse | null) {
  if (!info) return "";
  const migrations =
    info.migrations_applied?.map((row) => row.version).join(", ") ?? "";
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
  const [activeTab, setActiveTab] = useState<TabKey>("Home");
  const [settingsSection, setSettingsSection] = useState<SettingsSection>("About");
  const [developerMode, setDeveloperMode] = useState<boolean>(false);
  const [developerModeForced, setDeveloperModeForced] = useState<boolean>(false);
  const [url, setUrl] = useState("https://example.com");
  const [nativeStatus, setNativeStatus] = useState<string>("connecting…");
  const [snapshotJson, setSnapshotJson] = useState<string>("");
  const [interactablesJson, setInteractablesJson] = useState<string>("");
  const [adapterRunJson, setAdapterRunJson] = useState<string>("");
  const [adapterRunObj, setAdapterRunObj] = useState<any>(null);
  const [lastAdapterStartUrl, setLastAdapterStartUrl] = useState<string>("");
  const [logsJson, setLogsJson] = useState<string>("");
  const [logFilter, setLogFilter] = useState<string>("");
  const [rebuildFilter, setRebuildFilter] = useState<string>("");
  const [safeOverride, setSafeOverride] = useState<boolean>(false);
  const [snapshotNote, setSnapshotNote] = useState<string>("");
  const [snapshotModalOpen, setSnapshotModalOpen] = useState<boolean>(false);
  const [snapshotBusy, setSnapshotBusy] = useState<boolean>(false);
  const [snapshotError, setSnapshotError] = useState<string>("");
  const [freezeOp, setFreezeOp] = useState<OpStatusResponse | null>(null);
  const [snapshotLastId, setSnapshotLastId] = useState<string>("");
  const [restoreBusy, setRestoreBusy] = useState<boolean>(false);
  const [restoreError, setRestoreError] = useState<string>("");
  const [restoreResult, setRestoreResult] = useState<any>(null);
  const [snapshotRows, setSnapshotRows] = useState<QueryViewRow[]>([]);
  const [snapshotLoading, setSnapshotLoading] = useState<boolean>(false);
  const [snapshotListError, setSnapshotListError] = useState<string>("");
  const [workspaceSchemas, setWorkspaceSchemas] = useState<SchemaRow[]>([]);
  const [workspaceViews, setWorkspaceViews] = useState<ViewRow[]>([]);
  const [workspaceViewId, setWorkspaceViewId] = useState<string>("");
  const [workspaceViewName, setWorkspaceViewName] = useState<string>("Runs");
  const [workspaceColumns, setWorkspaceColumns] = useState<string[]>([]);
  const [workspaceRows, setWorkspaceRows] = useState<QueryViewRow[]>([]);
  const [workspaceNextCursor, setWorkspaceNextCursor] = useState<ViewCursor | null>(null);
  const [workspacePropTypes, setWorkspacePropTypes] = useState<Record<string, string>>({});
  const [workspaceLoading, setWorkspaceLoading] = useState<boolean>(false);
  const [workspaceError, setWorkspaceError] = useState<string>("");
  const [workspaceSchemaId, setWorkspaceSchemaId] = useState<string>("");
  const [workspaceSchemaName, setWorkspaceSchemaName] = useState<string>("");
  const [reindexFromBeginning, setReindexFromBeginning] = useState<boolean>(false);
  const [reindexBusy, setReindexBusy] = useState<boolean>(false);
  const [reindexOp, setReindexOp] = useState<OpStatusResponse | null>(null);
  const [indexerStatus, setIndexerStatus] = useState<IndexerStatusResponse | null>(null);
  const [indexerStatusError, setIndexerStatusError] = useState<string>("");
  const [selectedPageId, setSelectedPageId] = useState<string>("");
  const [pageTitle, setPageTitle] = useState<string>("");
  const [pageChildren, setPageChildren] = useState<BlockWithProperties[]>([]);
  const [pageChildrenLoading, setPageChildrenLoading] = useState<boolean>(false);
  const [pageChildrenError, setPageChildrenError] = useState<string>("");
  const [systemBlockExpanded, setSystemBlockExpanded] = useState<Record<string, boolean>>({});
  const [systemBlockDetails, setSystemBlockDetails] = useState<
    Record<string, { loading: boolean; error?: string; data?: BlockWithProperties }>
  >({});
  const [selectedRowId, setSelectedRowId] = useState<string>("");
  const [runDetail, setRunDetail] = useState<RunDetailResponse | null>(null);
  const [runDetailLoading, setRunDetailLoading] = useState<boolean>(false);
  const [runDetailError, setRunDetailError] = useState<string>("");
  const [selectedEventId, setSelectedEventId] = useState<string>("");
  const [eventPayload, setEventPayload] = useState<LogEventPayloadResponse | null>(null);
  const [eventPayloadLoading, setEventPayloadLoading] = useState<boolean>(false);
  const [eventPayloadError, setEventPayloadError] = useState<string>("");
  const [buildInfo, setBuildInfo] = useState<BuildInfoResponse | null>(null);
  const [buildInfoLoading, setBuildInfoLoading] = useState<boolean>(false);
  const [buildInfoError, setBuildInfoError] = useState<string>("");
  const [buildInfoCopied, setBuildInfoCopied] = useState<string>("");
  const [supportIncludeDb, setSupportIncludeDb] = useState<boolean>(false);
  const [supportIncludeFullActions, setSupportIncludeFullActions] =
    useState<boolean>(false);
  const [supportIncludeSnapshots, setSupportIncludeSnapshots] =
    useState<boolean>(false);
  const [supportRedactUrls, setSupportRedactUrls] = useState<boolean>(true);
  const [supportExporting, setSupportExporting] = useState<boolean>(false);
  const [supportError, setSupportError] = useState<string>("");
  const [supportPath, setSupportPath] = useState<string>("");
  const [supportDir, setSupportDir] = useState<string>("");
  const [shareName, setShareName] = useState<string>("Integritellent Template");
  const [shareDescription, setShareDescription] = useState<string>("");
  const [shareOutDir, setShareOutDir] = useState<string>("");
  const [shareExportDir, setShareExportDir] = useState<string>("");
  const [shareZipPath, setShareZipPath] = useState<string>("");
  const [shareReadmePath, setShareReadmePath] = useState<string>("");
  const [shareShareCardPath, setShareShareCardPath] = useState<string>("");
  const [shareCardText, setShareCardText] = useState<string>("");
  const [shareExporting, setShareExporting] = useState<boolean>(false);
  const [shareExportError, setShareExportError] = useState<string>("");
  const [shareImporting, setShareImporting] = useState<boolean>(false);
  const [shareImportError, setShareImportError] = useState<string>("");
  const [shareImportBanner, setShareImportBanner] = useState<string>("");
  const [templatesBuiltIn, setTemplatesBuiltIn] = useState<TemplateEntry[]>([]);
  const [templatesUser, setTemplatesUser] = useState<TemplateEntry[]>([]);
  const [templatesLoading, setTemplatesLoading] = useState<boolean>(false);
  const [templatesError, setTemplatesError] = useState<string>("");
  const [lastRestoreAt, setLastRestoreAt] = useState<number | null>(null);
  const [lastRestoreId, setLastRestoreId] = useState<string>("");
  const workspaceRootId = "page_home";
  const effectiveDeveloperMode = developerMode || developerModeForced;
  const tabs = baseTabs;
  const settingsTabs: SettingsSection[] = effectiveDeveloperMode
    ? ["About", "Support", "Share", "Advanced", "Developer"]
    : ["About", "Support", "Share", "Advanced"];

  // Derived data for the REBUILD wizard panel (referenced by render helpers below).
  // Keep these above any closures/JSX that access them to avoid TS TDZ errors.
  const rebuild =
    adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
  const rebuildCandidates: any[] = rebuild?.candidates ?? [];
  const rebuildRecommendations: any[] = rebuild?.recommendations ?? [];
  const reasonDetail = rebuild?.reason_detail ?? null;
  const partsMismatched: string[] = reasonDetail?.parts_mismatched ?? [];
  const partsMissing: string[] = reasonDetail?.parts_missing ?? [];
  const missingElements: string[] = reasonDetail?.missing_elements ?? [];
  const assertionsFailed: string[] = reasonDetail?.assertions_failed ?? [];

  useEffect(() => {
    (async () => {
      try {
        const resp = await nativeCall<{ ok: boolean; version?: string }>("ping");
        setNativeStatus(resp.ok ? `connected (native ${resp.version ?? "?"})` : "not ok");
      } catch (e) {
        setNativeStatus(`native unavailable: ${(e as Error).message}`);
      }
    })();
  }, []);

  useEffect(() => {
    (async () => {
      try {
        const resp = await nativeCall<UiSettingsResponse>("app.getUiSettings");
        const forced = Boolean(resp.dev_ui_forced);
        setDeveloperMode(Boolean(resp.developer_mode) || forced);
        setDeveloperModeForced(forced);
      } catch {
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
    if (activeTab !== "Settings") return;
    if (settingsSection !== "Developer" || !effectiveDeveloperMode) return;
    let alive = true;
    const tick = async () => {
      try {
        const r = await nativeCall("tailLogs", { max_lines: 200, filter: logFilter });
        if (alive) setLogsJson(JSON.stringify(r, null, 2));
      } catch (e) {
        if (alive) setLogsJson(`tailLogs failed: ${(e as Error).message}`);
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
    if (activeTab !== "Settings") return;
    if (settingsSection !== "About") return;
    void refreshBuildInfo();
  }, [activeTab, settingsSection]);

  useEffect(() => {
    if (activeTab !== "Templates") return;
    void refreshTemplates();
  }, [activeTab]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
    let alive = true;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    (async () => {
      try {
        const schemaResp = await nativeCall<ListSchemasResponse>("workspace.listSchemas", {});
        if (!alive) return;
        const schemas = schemaResp.rows ?? [];
        setWorkspaceSchemas(schemas);
        let nextSchemaId = workspaceSchemaId;
        if (!nextSchemaId || !schemas.find((row) => row.schema_id === nextSchemaId)) {
          const defaultSchema =
            schemas.find((row) => row.schema_id === "runs") ?? schemas[0];
          nextSchemaId = defaultSchema?.schema_id ?? "";
          setWorkspaceSchemaId(nextSchemaId);
        }
      } catch (e) {
        if (alive) setWorkspaceError((e as Error).message);
      } finally {
        if (alive) setWorkspaceLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeTab, workspaceSchemaId]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
    if (!workspaceSchemaId) return;
    let alive = true;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    (async () => {
      try {
        const schemaRow = workspaceSchemas.find(
          (row) => row.schema_id === workspaceSchemaId
        );
        setWorkspaceSchemaName(schemaRow?.name ?? workspaceSchemaId);
        const parsedSchema = parseSchemaJson(schemaRow?.schema_json);
        const nextTypes: Record<string, string> = {};
        if (parsedSchema?.properties) {
          for (const [key, value] of Object.entries(parsedSchema.properties)) {
            if (value?.type) {
              nextTypes[key] = value.type;
            }
          }
        }
        setWorkspacePropTypes(nextTypes);

        const viewsResp = await nativeCall<ListViewsResponse>("workspace.listViews", {
          schema_id: workspaceSchemaId
        });
        if (!alive) return;
        const views = viewsResp.rows ?? [];
        setWorkspaceViews(views);
        let nextView =
          views.find((row) => row.view_id === workspaceViewId) ??
          views.find((row) => row.view_id.endsWith("_all")) ??
          views[0];
        if (!nextView) {
          throw new Error("views not found");
        }
        setWorkspaceViewId(nextView.view_id);
        setWorkspaceViewName(nextView.name ?? nextView.view_id);

        const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
          view_id: nextView.view_id
        });
        if (!alive) return;
        setWorkspaceColumns(resp.columns ?? []);
        setWorkspaceRows(resp.rows ?? []);
        setWorkspaceNextCursor(resp.next_cursor ?? null);
        setSelectedRowId("");
        setRunDetail(null);
        setSelectedEventId("");
        setEventPayload(null);
        setSelectedPageId("");
      } catch (e) {
        if (alive) setWorkspaceError((e as Error).message);
      } finally {
        if (alive) setWorkspaceLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeTab, workspaceSchemaId, workspaceSchemas, workspaceViewId]);

  useEffect(() => {
    if (activeTab !== "Home" && activeTab !== "Timeline") return;
    void refreshSnapshots();
  }, [activeTab]);

  useEffect(() => {
    if (activeTab !== "Home" && activeTab !== "Workspace") return;
    let alive = true;
    const tick = async () => {
      try {
        const resp = await nativeCall<IndexerStatusResponse>("workspace.getIndexerStatus", {});
        if (!alive) return;
        setIndexerStatus(resp);
        setIndexerStatusError("");
      } catch (e) {
        if (!alive) return;
        setIndexerStatusError((e as Error).message);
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
    if (activeTab !== "Workspace") return;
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
      setPageTitle(
        typeof currentRow.values?._title === "string" ? currentRow.values._title : ""
      );
    }
    nativeCall<{ ok: boolean; rows: BlockWithProperties[] }>("workspace.listChildren", {
      parent_id: selectedPageId
    })
      .then((resp) => {
        if (!alive) return;
        setPageChildren(resp.rows ?? []);
      })
      .catch((e) => {
        if (alive) setPageChildrenError((e as Error).message);
      })
      .finally(() => {
        if (alive) setPageChildrenLoading(false);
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
    if (activeTab !== "Workspace") return;
    if (workspaceSchemaId !== "runs") return;
    if (!selectedRowId) return;
    let alive = true;
    setRunDetailLoading(true);
    setRunDetailError("");
    nativeCall<RunDetailResponse>("workspace.getRunDetail", {
      run_id: selectedRowId,
      events_limit: 100
    })
      .then((resp) => {
        if (!alive) return;
        setRunDetail(resp);
        setSelectedEventId("");
        setEventPayload(null);
        setEventPayloadError("");
      })
      .catch((e) => {
        if (!alive) return;
        setRunDetail(null);
        setRunDetailError((e as Error).message);
      })
      .finally(() => {
        if (alive) setRunDetailLoading(false);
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
        const indexerState =
          indexerStatus?.state ?? (indexerStatusError ? "error" : "unknown");
        const indexerLastIndex = indexerStatus?.last_index_time ?? 0;
        const indexerOffset = indexerStatus?.last_offset ?? 0;
        const indexerError = indexerStatusError || indexerStatus?.last_error || "";

        return (
          <div className="home-grid">
            {shareImportBanner ? (
              <div className="info-banner">
                <span>{shareImportBanner}</span>
                <button onClick={() => setShareImportBanner("")}>Dismiss</button>
              </div>
            ) : null}
            <div className="card home-card">
              <div className="section-title">Quick actions</div>
              <div className="home-actions">
                <label className="field">
                  <span className="muted">Open URL</span>
                  <div className="field-row">
                    <input
                      value={url}
                      onChange={(e) => setUrl(e.target.value)}
                      placeholder="https://example.com"
                    />
                    <button
                      className="button primary"
                      onClick={() => openUrl(url)}
                      disabled={!url.trim()}
                    >
                      Open URL
                    </button>
                  </div>
                </label>
                <div className="home-buttons">
                  <button onClick={() => void importShareTemplate()} disabled={shareImporting}>
                    {shareImporting ? "Importing..." : "Import Template"}
                  </button>
                  <button
                    onClick={() => {
                      setSnapshotError("");
                      setSnapshotModalOpen(true);
                    }}
                    disabled={snapshotBusy}
                  >
                    {snapshotBusy ? "Freezing..." : "Create Snapshot"}
                  </button>
                  <button
                    onClick={() => void restoreSnapshot(snapshotLastId)}
                    disabled={!snapshotLastId || restoreBusy}
                  >
                    {restoreBusy ? "Restoring..." : "Restore Latest"}
                  </button>
                </div>
                {snapshotError ? <div className="muted">{snapshotError}</div> : null}
                {restoreError ? <div className="muted">{restoreError}</div> : null}
              </div>
            </div>
            <div className="card home-card">
              <div className="section-title">Pinned snapshots</div>
              {pinnedSnapshots.length ? (
                <div className="mini-list">
                  {pinnedSnapshots.slice(0, 4).map((row) => (
                    <div key={row.block_id} className="mini-row">
                      <span className="mono">{shortText(row.block_id, 18)}</span>
                      <span className="muted">{formatTs(row.updated_at) || "-"}</span>
                      <button onClick={() => void restoreSnapshot(row.block_id)}>Restore</button>
                    </div>
                  ))}
                </div>
              ) : (
                <div className="muted">No pinned snapshots yet.</div>
              )}
              <div className="home-meta">
                <div>
                  <span className="muted">Last snapshot</span>
                  <span className="mono">
                    {snapshotLastId ? shortText(snapshotLastId, 18) : "-"}
                  </span>
                </div>
                <div>
                  <span className="muted">Last restore</span>
                  <span className="mono">
                    {lastRestoreId ? shortText(lastRestoreId, 18) : "-"}
                  </span>
                </div>
              </div>
              <div className="muted">
                {lastSnapshotTs ? `Updated ${lastSnapshotTs}` : "No snapshots yet."}
              </div>
              {lastRestoreAt ? (
                <div className="muted">Restored at {lastRestoreLabel}</div>
              ) : null}
            </div>
            <div className="card home-card">
              <div className="section-title">Indexer status</div>
              <div className="status-row">
                <span className={`status-pill ${indexerState}`}>{indexerState}</span>
                <span className="muted">Last index</span>
                <span>{formatTs(indexerLastIndex) || "-"}</span>
              </div>
              <div className="kv-grid indexer-grid">
                <div className="kv">
                  <span className="muted">Last offset</span>
                  <span>{indexerOffset}</span>
                </div>
                <div className="kv">
                  <span className="muted">Tracked snapshots</span>
                  <span>{snapshotRows.length}</span>
                </div>
              </div>
              {indexerError ? (
                <div className="muted" style={{ marginTop: 6 }}>
                  {indexerError}
                </div>
              ) : null}
            </div>
          </div>
        );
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
        const selectedRow =
          selectedRowId && workspaceRows.length
            ? workspaceRows.find((row) => row.block_id === selectedRowId)
            : null;

        return (
          <div className="workspace-shell">
            <div className="card workspace-sidebar">
              <div className="section-title">Schemas</div>
              {workspaceError ? <div className="muted">{workspaceError}</div> : null}
              <div className="sidebar-list">
                {workspaceSchemas.map((schema) => (
                  <button
                    key={schema.schema_id}
                    className={`sidebar-item ${workspaceSchemaId === schema.schema_id ? "active" : ""
                      }`}
                    onClick={() => setWorkspaceSchemaId(schema.schema_id)}
                  >
                    <div className="sidebar-title">{schema.name ?? schema.schema_id}</div>
                    <div className="muted">{schema.schema_id}</div>
                  </button>
                ))}
                {!workspaceSchemas.length && workspaceLoading ? (
                  <div className="muted">loading...</div>
                ) : null}
              </div>
              <div className="divider" />
              <div className="section-title">Views</div>
              <div className="sidebar-list">
                {workspaceViews.map((view) => (
                  <button
                    key={view.view_id}
                    className={`sidebar-item ${workspaceViewId === view.view_id ? "active" : ""
                      }`}
                    onClick={() => setWorkspaceViewId(view.view_id)}
                  >
                    <div className="sidebar-title">{view.name ?? view.view_id}</div>
                    <div className="muted">{view.view_type}</div>
                  </button>
                ))}
                {!workspaceViews.length && workspaceLoading ? (
                  <div className="muted">loading...</div>
                ) : null}
              </div>
            </div>
            <div className="workspace-main">
              {shareImportBanner ? (
                <div className="info-banner">
                  <span>{shareImportBanner}</span>
                  <button onClick={() => setShareImportBanner("")}>Dismiss</button>
                </div>
              ) : null}
              <div className="card workspace-table">
                <div className="workspace-header">
                  <div>{workspaceSchemaName || "Workspace"}</div>
                  <span className="muted">{workspaceViewName}</span>
                  <div className="spacer" />
                  {workspaceSchemaId === "runs" ? (
                    <>
                      <label className="checkbox">
                        <input
                          type="checkbox"
                          checked={reindexFromBeginning}
                          onChange={(e) => setReindexFromBeginning(e.target.checked)}
                        />
                        <span>from beginning</span>
                      </label>
                      <button
                        onClick={() => void requestReindex()}
                        disabled={workspaceLoading || reindexBusy}
                      >
                        {reindexBusy ? "Reindexing..." : "Reindex logs"}
                      </button>
                    </>
                  ) : null}
                  <button onClick={() => void refreshWorkspaceView()} disabled={workspaceLoading}>
                    Refresh
                  </button>
                  {workspaceNextCursor ? (
                    <button
                      onClick={() => void loadMoreWorkspaceRows()}
                      disabled={workspaceLoading}
                    >
                      Load more
                    </button>
                  ) : null}
                </div>
                {workspaceLoading ? <div className="muted">loading...</div> : null}
                {workspaceError ? <div className="muted">{workspaceError}</div> : null}
                {workspaceSchemaId === "runs" ? (
                  <div className="muted" style={{ marginTop: 6 }}>
                    <div>
                      Indexer: <span className="mono">{indexerStatus?.state || "-"}</span>
                      {typeof indexerStatus?.last_offset === "number"
                        ? ` · offset ${indexerStatus.last_offset}`
                        : ""}
                      {indexerStatus?.last_error ? ` · ${indexerStatus.last_error}` : ""}
                    </div>
                    {reindexOp ? (
                      <div>
                        Reindex op: <span className="mono">{reindexOp.state}</span>
                        {reindexOp.message ? ` · ${reindexOp.message}` : ""}
                        <button
                          style={{ marginLeft: 8 }}
                          onClick={async () => {
                            try {
                              await copyDiagnostics("reindex", {
                                op_id: reindexLastOpId,
                                from_beginning: reindexFromBeginning,
                                timed_out: reindexTimedOut,
                                status: reindexOp
                              });
                            } catch {
                            }
                          }}
                        >
                          Copy diagnostics
                        </button>
                        {reindexTimedOut ? (
                          <button
                            style={{ marginLeft: 8 }}
                            onClick={() => void requestReindex()}
                            disabled={workspaceLoading || reindexBusy}
                          >
                            Retry
                          </button>
                        ) : null}
                      </div>
                    ) : null}
                  </div>
                ) : null}
                <div className="runs-table">
                  <div className="runs-row runs-header" style={rowGridStyle}>
                    {rowColumns.map((column) => (
                      <div key={column} className="cell">
                        {columnLabel(column)}
                      </div>
                    ))}
                  </div>
                  {workspaceRows.map((row) => (
                    <div
                      key={row.block_id}
                      className={`runs-row ${selectedRowId === row.block_id ? "active" : ""}`}
                      style={rowGridStyle}
                      onClick={() => {
                        setSelectedRowId(row.block_id);
                        if (workspaceSchemaId === "pages") {
                          setSelectedPageId(row.block_id);
                        } else {
                          setSelectedPageId("");
                        }
                      }}
                    >
                      {rowColumns.map((column) => {
                        const rawValue = row.values?.[column];
                        const value =
                          column === "_title" && (rawValue === null || rawValue === undefined)
                            ? row.block_id
                            : rawValue;
                        return (
                          <div key={`${row.block_id}_${column}`} className="cell">
                            {formatViewValue(value, workspacePropTypes[column])}
                          </div>
                        );
                      })}
                    </div>
                  ))}
                </div>
                {!workspaceRows.length && !workspaceLoading ? (
                  <div className="muted" style={{ marginTop: 8 }}>
                    No rows yet.
                  </div>
                ) : null}
              </div>
              <div className="card workspace-detail">
                <div className="workspace-header">
                  <div>Detail</div>
                  <div className="spacer" />
                  {selectedRowId ? (
                    <span className="mono">{shortText(selectedRowId, 18)}</span>
                  ) : null}
                </div>
                {!selectedRowId ? (
                  <div className="muted" style={{ marginTop: 6 }}>
                    Select a row to view details.
                  </div>
                ) : null}
                {selectedRowId && workspaceSchemaId === "runs" ? (
                  <>
                    {runDetailLoading ? <div className="muted">loading...</div> : null}
                    {runDetailError ? <div className="muted">{runDetailError}</div> : null}
                    {runDetail ? (
                      <>
                        <div className="detail-section">
                          <div className="section-title">Run</div>
                          <div className="kv-grid">
                            <div className="kv">
                              <span className="muted">Title</span>
                              <span>{runTitle || "-"}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">Status</span>
                              <span>{runStatus || "-"}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">Origin</span>
                              <span>{runOrigin || "-"}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">URL</span>
                              <span>{shortText(runUrl || "-", 40)}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">Started</span>
                              <span>{formatTs(runStarted)}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">Ended</span>
                              <span>{formatTs(runEnded)}</span>
                            </div>
                            <div className="kv">
                              <span className="muted">Updated</span>
                              <span>{formatTs(runDetail.run.block.updated_at_ms)}</span>
                            </div>
                          </div>
                        </div>

                        {runDetail.rebuilds.length ? (
                          <div className="detail-section">
                            <div className="section-title">Rebuilds</div>
                            <div className="rebuild-list">
                              {runDetail.rebuilds.map((rebuild) => {
                                const props = rebuild.properties ?? {};
                                const title = propString(props, "_title") || rebuild.block.id;
                                const status = propString(props, "_status");
                                const reason = propString(props, "_reason");
                                const patch = propString(props, "_patch_summary");
                                return (
                                  <div key={rebuild.block.id} className="rebuild-card">
                                    <div className="rebuild-title">{shortText(title, 48)}</div>
                                    <div className="muted">status: {status || "-"}</div>
                                    {reason ? (
                                      <div className="muted">
                                        reason: {shortText(reason, 60)}
                                      </div>
                                    ) : null}
                                    {patch ? (
                                      <div className="muted">
                                        patch: {shortText(patch, 60)}
                                      </div>
                                    ) : null}
                                  </div>
                                );
                              })}
                            </div>
                          </div>
                        ) : null}

                        <div className="detail-section">
                          <div className="section-title">Events</div>
                          <div className="events-table">
                            <div className="events-row events-header">
                              <div className="cell">Time</div>
                              <div className="cell">Type</div>
                              <div className="cell">Summary</div>
                            </div>
                            {runDetail.events.map((event) => (
                              <div
                                key={event.event_id}
                                className={`events-row ${selectedEventId === event.event_id ? "active" : ""
                                  }`}
                                onClick={() => void loadEventPayload(event.event_id)}
                              >
                                <div className="cell">{formatTs(event.ts_ms)}</div>
                                <div className="cell">{event.event_type}</div>
                                <div className="cell">
                                  {shortText(event.summary || event.event_type, 64)}
                                </div>
                              </div>
                            ))}
                          </div>
                          {runDetail.events_next_cursor ? (
                            <button
                              style={{ marginTop: 8 }}
                              onClick={() => void loadMoreEvents()}
                              disabled={runDetailLoading}
                            >
                              Load more events
                            </button>
                          ) : null}
                        </div>

                        <div className="detail-section">
                          <div className="section-title">Payload</div>
                          {eventPayloadLoading ? <div className="muted">loading...</div> : null}
                          {eventPayloadError ? (
                            <div className="muted">{eventPayloadError}</div>
                          ) : null}
                          {eventPayload ? (
                            <pre className="mono payload-box">
                              {JSON.stringify(eventPayload.payload, null, 2)}
                            </pre>
                          ) : (
                            <div className="muted">Select an event to load payload.</div>
                          )}
                        </div>
                      </>
                    ) : null}
                  </>
                ) : null}
                {selectedRowId && workspaceSchemaId === "pages" ? (
                  <>
                    <div className="detail-section">
                      <div className="section-title">Page editor</div>
                      {!selectedPageId ? (
                        <div className="muted" style={{ marginTop: 6 }}>
                          Select a page to edit.
                        </div>
                      ) : null}
                      {selectedPageId ? (
                        <>
                          <input
                            className="page-title-input"
                            value={pageTitle}
                            onChange={(e) => setPageTitle(e.target.value)}
                            onBlur={() => void savePageTitle()}
                            placeholder="Untitled"
                          />
                          {pageChildrenError ? (
                            <div className="muted">{pageChildrenError}</div>
                          ) : null}
                          {pageChildrenLoading ? <div className="muted">loading...</div> : null}
                          <div className="page-blocks">
                            {pageChildren.map((child, index) => {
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
                              return (
                                <div
                                  key={child.block.id}
                                  className={`page-block ${isSystem ? "system-block" : ""}`}
                                >
                                  {isSystem ? (
                                    <>
                                      <div className="block-header">
                                        <span className="system-block-title">
                                          System block: {child.block.type}
                                        </span>
                                        <div className="spacer" />
                                        <button
                                          onClick={() => {
                                            const nextExpanded = !isExpanded;
                                            setSystemBlockExpanded((prev) => ({
                                              ...prev,
                                              [child.block.id]: nextExpanded
                                            }));
                                            if (nextExpanded) {
                                              void loadSystemBlock(child.block.id);
                                            }
                                          }}
                                        >
                                          {isExpanded ? "Hide JSON" : "View JSON"}
                                        </button>
                                      </div>
                                      <div className="system-block-body">
                                        <div className="system-block-id">
                                          <span className="muted">block_id</span>
                                          <span className="mono">{child.block.id}</span>
                                          <button
                                            className="system-block-copy"
                                            onClick={() => void copyBlockId(child.block.id)}
                                          >
                                            Copy
                                          </button>
                                        </div>
                                        <div className="system-block-preview">
                                          <div className="muted">Preview</div>
                                          {previewEntries.length ? (
                                            previewEntries.map((entry) => (
                                              <div
                                                key={`${child.block.id}_${entry.key}`}
                                                className="system-block-kv"
                                              >
                                                <span className="muted">{entry.label}</span>
                                                <span>{entry.value}</span>
                                              </div>
                                            ))
                                          ) : (
                                            <div className="muted">(no preview properties)</div>
                                          )}
                                        </div>
                                        {isExpanded ? (
                                          <div className="system-block-json">
                                            {systemDetail?.loading
                                              ? "loading..."
                                              : systemDetail?.error
                                                ? systemDetail.error
                                                : systemDetail?.data
                                                  ? JSON.stringify(
                                                    systemDetail.data.properties ?? {},
                                                    null,
                                                    2
                                                  )
                                                  : "(no data)"}
                                          </div>
                                        ) : null}
                                      </div>
                                    </>
                                  ) : (
                                    <>
                                      <div className="block-header">
                                        <span className="muted">{child.block.type}</span>
                                        <div className="spacer" />
                                        <button
                                          onClick={() =>
                                            void moveChildBlock(child.block.id, index - 1)
                                          }
                                          disabled={index === 0 || pageChildrenLoading}
                                        >
                                          Up
                                        </button>
                                        <button
                                          onClick={() =>
                                            void moveChildBlock(child.block.id, index + 1)
                                          }
                                          disabled={
                                            index >= pageChildren.length - 1 || pageChildrenLoading
                                          }
                                        >
                                          Down
                                        </button>
                                        <button
                                          onClick={() => void deleteChildBlock(child.block.id)}
                                          disabled={pageChildrenLoading}
                                        >
                                          Delete
                                        </button>
                                      </div>
                                      {isParagraph ? (
                                        <textarea
                                          className="page-textarea"
                                          value={textValue}
                                          onChange={(e) =>
                                            updateChildLocal(
                                              child.block.id,
                                              "text",
                                              e.target.value
                                            )
                                          }
                                          onBlur={(e) =>
                                            void saveChildProp(
                                              child.block.id,
                                              "text",
                                              e.target.value
                                            )
                                          }
                                          placeholder="Write a paragraph..."
                                        />
                                      ) : null}
                                      {isCode ? (
                                        <>
                                          <input
                                            className="page-code-lang"
                                            value={langValue}
                                            onChange={(e) =>
                                              updateChildLocal(
                                                child.block.id,
                                                "language",
                                                e.target.value
                                              )
                                            }
                                            onBlur={(e) =>
                                              void saveChildProp(
                                                child.block.id,
                                                "language",
                                                e.target.value
                                              )
                                            }
                                            placeholder="language"
                                          />
                                          <textarea
                                            className="page-code"
                                            value={codeValue}
                                            onChange={(e) =>
                                              updateChildLocal(
                                                child.block.id,
                                                "code",
                                                e.target.value
                                              )
                                            }
                                            onBlur={(e) =>
                                              void saveChildProp(
                                                child.block.id,
                                                "code",
                                                e.target.value
                                              )
                                            }
                                            placeholder="Code..."
                                          />
                                        </>
                                      ) : null}
                                    </>
                                  )}
                                </div>
                              );
                            })}
                          </div>
                          <div className="page-actions">
                            <button
                              onClick={() => void addChildBlock("paragraph")}
                              disabled={pageChildrenLoading}
                            >
                              Add paragraph
                            </button>
                            <button
                              onClick={() => void addChildBlock("code")}
                              disabled={pageChildrenLoading}
                            >
                              Add code
                            </button>
                          </div>
                        </>
                      ) : null}
                    </div>
                  </>
                ) : null}
                {selectedRowId &&
                  workspaceSchemaId !== "runs" &&
                  workspaceSchemaId !== "pages" ? (
                  <div className="detail-section">
                    <div className="section-title">Row detail</div>
                    {selectedRow?.values ? (
                      <div className="kv-grid">
                        {Object.entries(selectedRow.values).map(([key, value]) => (
                          <div key={key} className="kv">
                            <span className="muted">{columnLabel(key)}</span>
                            <span>{formatViewValue(value, workspacePropTypes[key])}</span>
                          </div>
                        ))}
                      </div>
                    ) : (
                      <div className="muted">No detail values available.</div>
                    )}
                  </div>
                ) : null}
              </div>
            </div>
          </div>
        );
      }
      case "Timeline":
        return (
          <div className="card">
            <div className="workspace-header">
              <div>Snapshot timeline</div>
              <div className="spacer" />
              <button
                onClick={() => {
                  setSnapshotError("");
                  setSnapshotModalOpen(true);
                }}
                disabled={snapshotBusy}
              >
                {snapshotBusy ? "Freezing..." : "Freeze now"}
              </button>
              <button
                onClick={() => void restoreSnapshot(snapshotLastId)}
                disabled={!snapshotLastId || restoreBusy}
              >
                {restoreBusy ? "Restoring..." : "Restore Latest"}
              </button>
              <button onClick={() => void refreshSnapshots()} disabled={snapshotLoading}>
                Refresh
              </button>
            </div>
            {snapshotLastId ? (
              <div className="muted">
                Last snapshot: <span className="mono">{shortText(snapshotLastId, 18)}</span>
              </div>
            ) : (
              <div className="muted">Capture layout + url + scroll for the WebPanel.</div>
            )}
            {snapshotError ? <div className="muted">{snapshotError}</div> : null}
            {freezeOp ? (
              <div className="muted" style={{ marginTop: 6 }}>
                <div>
                  Freeze: <span className="mono">{freezeOp.state}</span>
                  {freezeOp.message ? ` · ${freezeOp.message}` : ""}
                </div>
                <button
                  onClick={async () => {
                    try {
                      await navigator.clipboard.writeText(
                        JSON.stringify(freezeOp, null, 2)
                      );
                    } catch {
                    }
                  }}
                >
                  Copy diagnostics
                </button>
              </div>
            ) : null}
            {restoreError ? <div className="muted">{restoreError}</div> : null}
            {restoreResult ? (
              <div className="muted" style={{ marginTop: 6 }}>
                <div>Restore: {restoreResult.overall_ok ? "ok" : "check failures"}</div>
                {restoreResult.results?.map((item: any) => (
                  <div key={`${item.block_id}_${item.url}`}>
                    {shortText(item.url || item.block_id, 48)} · nav{" "}
                    {item.navigated_ok ? "ok" : "fail"} · wait{" "}
                    {item.wait_ok ? "ok" : "fail"} · scroll{" "}
                    {item.scrolled_ok ? "ok" : "fail"}
                  </div>
                ))}
              </div>
            ) : null}
            {snapshotLoading ? <div className="muted">loading...</div> : null}
            {snapshotListError ? <div className="muted">{snapshotListError}</div> : null}
            <div className="snapshots-table">
              <div className="snapshots-row snapshots-header">
                <div className="cell">Created</div>
                <div className="cell">Kind</div>
                <div className="cell">Reason</div>
                <div className="cell">Note</div>
                <div className="cell">Pinned</div>
                <div className="cell">Actions</div>
              </div>
              {snapshotRows.map((row) => {
                const values = row.values ?? {};
                const pinned = Boolean(values._pinned);
                return (
                  <div key={row.block_id} className="snapshots-row">
                    <div className="cell">{formatTs(row.updated_at) || "-"}</div>
                    <div className="cell">{values._kind ?? "-"}</div>
                    <div className="cell">{values._reason ?? "-"}</div>
                    <div className="cell">
                      {values._note ? shortText(values._note, 40) : "-"}
                    </div>
                    <div className="cell">{pinned ? "yes" : "-"}</div>
                    <div className="cell">
                      <button onClick={() => void restoreSnapshot(row.block_id)}>Restore</button>
                      <button onClick={() => void pinSnapshot(row.block_id, !pinned)}>
                        {pinned ? "Unpin" : "Pin"}
                      </button>
                      <button onClick={() => void deleteSnapshot(row.block_id, pinned)}>
                        Delete
                      </button>
                    </div>
                  </div>
                );
              })}
              {!snapshotRows.length && !snapshotLoading ? (
                <div className="muted" style={{ marginTop: 8 }}>
                  No snapshots yet.
                </div>
              ) : null}
            </div>
          </div>
        );
      case "Templates":
        return (
          <div className="templates-shell">
            <div className="card templates-actions">
              <div className="workspace-header">
                <div>Templates</div>
                <div className="spacer" />
                <button
                  onClick={() => {
                    setActiveTab("Settings");
                    setSettingsSection("Share");
                  }}
                >
                  Export Template (Safe)
                </button>
                <button onClick={() => void importShareTemplate()} disabled={shareImporting}>
                  {shareImporting ? "Importing..." : "Import Template"}
                </button>
                <button onClick={() => void refreshTemplates()} disabled={templatesLoading}>
                  Refresh
                </button>
              </div>
              {templatesError ? <div className="muted">{templatesError}</div> : null}
              {templatesLoading ? <div className="muted">loading...</div> : null}
            </div>
            <div className="templates-grid">
              <div className="card">
                <div className="section-title">Built-in templates</div>
                {templatesBuiltIn.length ? (
                  <div className="template-list">
                    {templatesBuiltIn.map((entry) => (
                      <div key={entry.id} className="template-card">
                        <div className="template-title">{entry.name}</div>
                        <div className="muted">
                          {entry.description || "No description provided."}
                        </div>
                        <div className="template-meta">
                          Entry page:{" "}
                          <span className="mono">
                            {entry.entry_page_id ? shortText(entry.entry_page_id, 18) : "-"}
                          </span>
                        </div>
                        <div className="template-actions">
                          <button onClick={() => void importTemplateFromList(entry.zip_path)}>
                            Import
                          </button>
                          {entry.folder_path ? (
                            <button
                              onClick={async () => {
                                try {
                                  await openPath(entry.folder_path || entry.zip_path);
                                } catch (e) {
                                  setTemplatesError((e as Error).message);
                                }
                              }}
                            >
                              Open folder
                            </button>
                          ) : null}
                        </div>
                      </div>
                    ))}
                  </div>
                ) : (
                  <div className="muted">No built-in templates found.</div>
                )}
              </div>
              <div className="card">
                <div className="section-title">Your templates</div>
                {templatesUser.length ? (
                  <div className="template-list">
                    {templatesUser.map((entry) => (
                      <div key={entry.id} className="template-card">
                        <div className="template-title">{entry.name}</div>
                        <div className="muted">
                          {entry.description || "No description provided."}
                        </div>
                        <div className="template-meta">
                          Entry page:{" "}
                          <span className="mono">
                            {entry.entry_page_id ? shortText(entry.entry_page_id, 18) : "-"}
                          </span>
                        </div>
                        <div className="template-actions">
                          <button onClick={() => void importTemplateFromList(entry.zip_path)}>
                            Import
                          </button>
                          {entry.folder_path ? (
                            <button
                              onClick={async () => {
                                try {
                                  await openPath(entry.folder_path || entry.zip_path);
                                } catch (e) {
                                  setTemplatesError((e as Error).message);
                                }
                              }}
                            >
                              Open folder
                            </button>
                          ) : null}
                        </div>
                      </div>
                    ))}
                  </div>
                ) : (
                  <div className="muted">No user templates yet.</div>
                )}
              </div>
            </div>
          </div>
        );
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

        return (
          <div className="settings-shell">
            <div className="card settings-nav">
              <div className="section-title">Settings</div>
              {settingsTabs.map((section) => (
                <button
                  key={section}
                  className={`settings-link ${settingsSection === section ? "active" : ""
                    }`}
                  onClick={() => setSettingsSection(section)}
                >
                  {section}
                </button>
              ))}
            </div>
            <div className="settings-content">
              {settingsSection === "About" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>About</div>
                    <div className="spacer" />
                    <button onClick={() => void refreshBuildInfo()} disabled={buildInfoLoading}>
                      Refresh
                    </button>
                  </div>
                  {buildInfoError ? <div className="muted">{buildInfoError}</div> : null}
                  {buildInfoLoading ? <div className="muted">loading...</div> : null}
                  {info?.portable_ui_leakage ? (
                    <div className="warning-banner">
                      <div className="warning-title">Portable UI leakage detected</div>
                      <div>
                        This portable build resolved the UI from a repo/dev path. Packaging
                        should fail if this persists.
                      </div>
                    </div>
                  ) : null}
                  {info ? (
                    <div className="about-table">
                      {aboutRows.map((row) => (
                        <div key={row.label} className="about-row">
                          <span className="muted">{row.label}</span>
                          <span className="mono about-value">{row.value || "-"}</span>
                        </div>
                      ))}
                    </div>
                  ) : null}
                  <div className="about-actions">
                    <button onClick={() => void copyBuildInfo()} disabled={!info}>
                      Copy Info
                    </button>
                    {buildInfoCopied ? <span className="muted">{buildInfoCopied}</span> : null}
                  </div>
                </div>
              ) : null}
              {settingsSection === "Support" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>Support</div>
                    <div className="spacer" />
                    <button onClick={() => void exportSupportBundle()} disabled={supportExporting}>
                      {supportExporting ? "Exporting..." : "Export Support Bundle"}
                    </button>
                  </div>
                  <div className="muted" style={{ marginTop: 6 }}>
                    Safe by default. The database is excluded unless you opt in.
                  </div>
                  <div className="support-options">
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={supportIncludeDb}
                        onChange={(e) => setSupportIncludeDb(e.target.checked)}
                      />
                      <span>Include DB (may contain notes)</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={supportIncludeFullActions}
                        onChange={(e) => setSupportIncludeFullActions(e.target.checked)}
                      />
                      <span>Include full actions.jsonl</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={supportIncludeSnapshots}
                        onChange={(e) => setSupportIncludeSnapshots(e.target.checked)}
                      />
                      <span>Include snapshots</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={supportRedactUrls}
                        onChange={(e) => setSupportRedactUrls(e.target.checked)}
                      />
                      <span>Redact URLs</span>
                    </label>
                  </div>
                  {supportError ? <div className="muted">{supportError}</div> : null}
                  {supportPath ? (
                    <div className="support-result">
                      <span className="mono support-path">{supportPath}</span>
                      <button onClick={() => void openSupportFolder()}>Open Folder</button>
                    </div>
                  ) : null}
                </div>
              ) : null}
              {settingsSection === "Share" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>Share</div>
                    <div className="spacer" />
                    <button onClick={() => void exportShareTemplate()} disabled={shareExporting}>
                      {shareExporting ? "Exporting..." : "Export Template (Safe)"}
                    </button>
                  </div>
                  <div className="muted" style={{ marginTop: 6 }}>
                    Safe template export. URLs are sanitized. Runs, logs, snapshots, and sessions
                    are excluded.
                  </div>
                  <div className="share-form">
                    <label className="share-field">
                      <span className="muted">Template name</span>
                      <input
                        className="share-input"
                        value={shareName}
                        onChange={(e) => setShareName(e.target.value)}
                        placeholder="Template name"
                      />
                    </label>
                    <label className="share-field">
                      <span className="muted">Description (optional)</span>
                      <textarea
                        className="share-textarea"
                        value={shareDescription}
                        onChange={(e) => setShareDescription(e.target.value)}
                        placeholder="Short description"
                        rows={3}
                      />
                    </label>
                  </div>
                  <div className="share-actions">
                    <button onClick={() => void pickShareFolder()}>Choose Folder</button>
                    {shareOutDir ? (
                      <span className="mono share-path">{shareOutDir}</span>
                    ) : (
                      <span className="muted">Using default output folder.</span>
                    )}
                  </div>
                  {shareExportError ? <div className="muted">{shareExportError}</div> : null}
                  {shareZipPath ? (
                    <div className="share-result">
                      <span className="mono share-path">{shareZipPath}</span>
                      <button onClick={() => void openShareFolder()}>Open Folder</button>
                      <button onClick={() => void copyShareMessage()} disabled={!shareCardText}>
                        Copy Share Message
                      </button>
                    </div>
                  ) : null}
                  <div className="share-divider" />
                  <div className="share-import">
                    <div className="share-section-title">Import Template</div>
                    <button onClick={() => void importShareTemplate()} disabled={shareImporting}>
                      {shareImporting ? "Importing..." : "Import Template..."}
                    </button>
                    {shareImportError ? <div className="muted">{shareImportError}</div> : null}
                  </div>
                </div>
              ) : null}
              {settingsSection === "Advanced" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>Advanced</div>
                  </div>
                  <div className="muted" style={{ marginTop: 6 }}>
                    Enable developer tools and diagnostics panels.
                  </div>
                  <label className="checkbox" style={{ marginTop: 12 }}>
                    <input
                      type="checkbox"
                      checked={effectiveDeveloperMode}
                      onChange={(e) => void updateDeveloperMode(e.target.checked)}
                      disabled={developerModeForced}
                    />
                    <span>Developer Mode</span>
                  </label>
                  {developerModeForced ? (
                    <div className="muted" style={{ marginTop: 6 }}>
                      Forced via <span className="mono">--dev-ui</span>.
                    </div>
                  ) : null}
                </div>
              ) : null}
              {settingsSection === "Developer" && effectiveDeveloperMode ? (
                <div className="settings-stack">
                  <div className="card">
                    <div className="workspace-header">
                      <div>Developer controls</div>
                      <div className="spacer" />
                      {developerModeForced ? (
                        <span className="muted">--dev-ui</span>
                      ) : null}
                    </div>
                    <div className="dev-actions">
                      <label className="field">
                        <span className="muted">Open URL</span>
                        <div className="field-row">
                          <input
                            value={url}
                            onChange={(e) => setUrl(e.target.value)}
                            placeholder="https://example.com"
                          />
                          <button onClick={() => openUrl(url)} disabled={!url.trim()}>
                            Open URL
                          </button>
                        </div>
                      </label>
                      <div className="dev-buttons">
                        <button onClick={() => openUrl("http://localhost:5174/?v=v1")}>
                          Demo v1
                        </button>
                        <button onClick={() => openUrl("http://localhost:5174/?v=v2")}>
                          Demo v2
                        </button>
                        <button onClick={() => runAdapter("http://localhost:5174/?v=v1")}>
                          Run Adapter v1
                        </button>
                        <button onClick={() => runAdapter("http://localhost:5174/?v=v2")}>
                          Run Adapter v2
                        </button>
                        <button
                          onClick={async () => {
                            const next = !safeOverride;
                            await nativeCall("setSafeModeOverride", { enabled: next });
                            setSafeOverride(next);
                          }}
                        >
                          SAFE override: {safeOverride ? "ON" : "OFF"}
                        </button>
                      </div>
                    </div>
                  </div>
                  <div className="card">
                    <div className="workspace-header">
                      <div>Adapter run</div>
                    </div>
                    {adapterRunJson ? (
                      <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                        {adapterRunJson}
                      </pre>
                    ) : (
                      <div className="muted" style={{ marginTop: 6 }}>
                        Run an adapter to see output.
                      </div>
                    )}
                  </div>
                  {rebuild ? (
                    <div className="card">
                      <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
                        <div>REBUILD wizard</div>
                        <input
                          style={{ flex: 1 }}
                          value={rebuildFilter}
                          onChange={(e) => setRebuildFilter(e.target.value)}
                          placeholder="filter candidates"
                        />
                      </div>
                      <div className="muted" style={{ marginTop: 6 }}>
                        element: <span className="mono">{rebuild.element_name}</span> · reason:{" "}
                        <span className="mono">{rebuild.reason}</span>
                      </div>
                      {reasonDetail ? (
                        <div
                          className="muted"
                          style={{
                            marginTop: 6,
                            display: "flex",
                            flexDirection: "column",
                            gap: 4
                          }}
                        >
                          {partsMismatched.length ? (
                            <div>
                              fingerprint mismatch:{" "}
                              <span className="mono">{partsMismatched.join(", ")}</span>
                            </div>
                          ) : null}
                          {partsMissing.length ? (
                            <div>
                              fingerprint parts missing:{" "}
                              <span className="mono">{partsMissing.join(", ")}</span>
                            </div>
                          ) : null}
                          {missingElements.length ? (
                            <div>
                              missing elements:{" "}
                              <span className="mono">{missingElements.join(", ")}</span>
                            </div>
                          ) : null}
                          {assertionsFailed.length ? (
                            <div>
                              assertions failed:{" "}
                              <span className="mono">{assertionsFailed.join(", ")}</span>
                            </div>
                          ) : null}
                        </div>
                      ) : null}
                      {rebuildRecommendations.length ? (
                        <div
                          style={{
                            display: "flex",
                            flexDirection: "column",
                            gap: 6,
                            marginTop: 10
                          }}
                        >
                          <div className="muted">top recommendations</div>
                          {rebuildRecommendations.slice(0, 10).map((c, idx) => (
                            <button
                              key={`rec-${c.element_id ?? idx}`}
                              onClick={() => applyRebuildChoice(c)}
                            >
                              {c.role} - {c.name} (score{" "}
                              {c.score_total?.toFixed?.(2) ?? c.score_total})
                            </button>
                          ))}
                        </div>
                      ) : null}
                      <div
                        style={{
                          display: "flex",
                          flexDirection: "column",
                          gap: 6,
                          marginTop: 10
                        }}
                      >
                        {rebuildCandidates
                          .filter((c) => {
                            const text = `${c.role ?? ""} ${c.name ?? ""}`.toLowerCase();
                            return rebuildFilter ? text.includes(rebuildFilter.toLowerCase()) : true;
                          })
                          .slice(0, 50)
                          .map((c, idx) => (
                            <button
                              key={`${c.element_id ?? idx}`}
                              onClick={() => applyRebuildChoice(c)}
                            >
                              {c.role} - {c.name}
                            </button>
                          ))}
                      </div>
                      {rebuildCandidates.length > 50 ? (
                        <div className="muted" style={{ marginTop: 8 }}>
                          showing first 50 candidates
                        </div>
                      ) : null}
                    </div>
                  ) : null}
                  <div className="card">
                    <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
                      <div>ActionLog tail</div>
                      <input
                        style={{ flex: 1 }}
                        value={logFilter}
                        onChange={(e) => setLogFilter(e.target.value)}
                        placeholder="filter substring (optional)"
                      />
                    </div>
                    {logsJson ? (
                      <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                        {logsJson}
                      </pre>
                    ) : (
                      <div className="muted" style={{ marginTop: 6 }}>
                        waiting...
                      </div>
                    )}
                  </div>
                  <div className="card">
                    <div className="workspace-header">
                      <div>WebPanel snapshot</div>
                    </div>
                    <div style={{ display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }}>
                      <button
                        onClick={async () => {
                          const r = await nativeCall("getSnapshot");
                          setSnapshotJson(JSON.stringify(r, null, 2));
                        }}
                      >
                        getSnapshot
                      </button>
                      <button
                        onClick={async () => {
                          const r = await nativeCall("listInteractables");
                          setInteractablesJson(JSON.stringify(r, null, 2));
                        }}
                      >
                        listInteractables
                      </button>
                    </div>
                    {snapshotJson ? (
                      <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                        {snapshotJson}
                      </pre>
                    ) : null}
                    {interactablesJson ? (
                      <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                        {interactablesJson}
                      </pre>
                    ) : null}
                  </div>
                </div>
              ) : null}
            </div>
          </div>
        );
      }
      default:
        return null;
    }
  })();

  async function refreshBuildInfo() {
    setBuildInfoLoading(true);
    setBuildInfoError("");
    try {
      const resp = await nativeCall<BuildInfoResponse>("app.getBuildInfo");
      setBuildInfo(resp);
    } catch (e) {
      setBuildInfoError((e as Error).message);
    } finally {
      setBuildInfoLoading(false);
    }
  }

  async function copyBuildInfo() {
    const text = buildAboutText(buildInfo);
    if (!text) return;
    try {
      await navigator.clipboard.writeText(text);
      setBuildInfoCopied("Copied.");
    } catch {
      setBuildInfoCopied("Copy failed.");
    }
    window.setTimeout(() => setBuildInfoCopied(""), 1500);
  }

  async function exportSupportBundle() {
    setSupportExporting(true);
    setSupportError("");
    try {
      const resp = await nativeCall<{ ok: boolean; path?: string; dir?: string }>(
        "diagnostics.exportSupportBundle",
        {
          include_db: supportIncludeDb,
          include_full_actions: supportIncludeFullActions,
          include_snapshots: supportIncludeSnapshots,
          redact_urls: supportRedactUrls
        }
      );
      setSupportPath(resp.path ?? "");
      setSupportDir(resp.dir ?? "");
    } catch (e) {
      setSupportError((e as Error).message);
    } finally {
      setSupportExporting(false);
    }
  }

  async function openSupportFolder() {
    const target = supportDir || supportPath;
    if (!target) return;
    const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
    const folder = supportDir || (lastSlash > 0 ? target.slice(0, lastSlash) : target);
    try {
      await openPath(folder);
    } catch (e) {
      setSupportError((e as Error).message);
    }
  }

  async function pickShareFolder() {
    setShareExportError("");
    try {
      const resp = await nativeCall<PickPathResponse>("shell.pickFolder", {
        title: "Select Template Export Folder"
      });
      if (resp.canceled || !resp.path) return;
      setShareOutDir(resp.path);
    } catch (e) {
      setShareExportError((e as Error).message);
    }
  }

  async function exportShareTemplate() {
    setShareExporting(true);
    setShareExportError("");
    try {
      const params: Record<string, any> = {
        name: shareName,
        description: shareDescription
      };
      if (shareOutDir) {
        params.out_dir = shareOutDir;
      }
      const resp = await nativeCall<ShareExportResponse>("share.exportTemplateSafe", params);
      setShareExportDir(resp.output_dir ?? "");
      setShareZipPath(resp.zip_path ?? "");
      setShareReadmePath(resp.readme_path ?? "");
      setShareShareCardPath(resp.share_card_path ?? "");
      setShareCardText(resp.share_card_text ?? "");
    } catch (e) {
      setShareExportError((e as Error).message);
    } finally {
      setShareExporting(false);
    }
  }

  async function openShareFolder() {
    const target = shareExportDir || shareOutDir || shareZipPath;
    if (!target) return;
    const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
    const folder = lastSlash > 0 ? target.slice(0, lastSlash) : target;
    try {
      await openPath(folder);
    } catch (e) {
      setShareExportError((e as Error).message);
    }
  }

  async function copyShareMessage() {
    if (!shareCardText) return;
    try {
      await navigator.clipboard.writeText(shareCardText);
    } catch {
    }
  }

  async function importShareTemplate() {
    setShareImporting(true);
    setShareImportError("");
    try {
      const pick = await nativeCall<PickPathResponse>("shell.pickFile", {
        title: "Select Template Zip",
        filter_name: "Integritellent Template",
        filter_pattern: "*.integritellent-template.zip"
      });
      if (pick.canceled || !pick.path) {
        return;
      }
      await importTemplateZip(pick.path);
    } catch (e) {
      setShareImportError((e as Error).message);
    } finally {
      setShareImporting(false);
    }
  }

  async function importTemplateZip(zipPath: string) {
    const resp = await nativeCall<ShareImportResponse>("share.importTemplateSafe", {
      zip_path: zipPath
    });
    const entry = resp.entry_page_id ?? resp.opened_entry_page_id ?? "";
    setShareImportBanner(
      "Imported template. No account/session data included. URLs are sanitized."
    );
    setActiveTab("Workspace");
    setWorkspaceSchemaId("pages");
    setWorkspaceViewId("");
    setSelectedRowId(entry);
    setSelectedEventId("");
    setRunDetail(null);
    setEventPayload(null);
    setSelectedPageId(entry);
  }

  async function importTemplateFromList(zipPath: string) {
    setTemplatesError("");
    try {
      await importTemplateZip(zipPath);
    } catch (e) {
      setTemplatesError((e as Error).message);
    }
  }

  async function openPath(target: string) {
    if (!target) return;
    await nativeCall("filesystem.openPath", { path: target });
  }

  async function updateDeveloperMode(nextEnabled: boolean) {
    const prev = developerMode;
    setDeveloperMode(nextEnabled);
    try {
      await nativeCall("app.setUiSettings", { developer_mode: nextEnabled });
    } catch {
      setDeveloperMode(prev);
    }
  }

  async function refreshTemplates() {
    setTemplatesLoading(true);
    setTemplatesError("");
    try {
      const resp = await nativeCall<TemplateListResponse>("templates.list");
      setTemplatesBuiltIn(resp.built_in ?? []);
      setTemplatesUser(resp.user ?? []);
    } catch (e) {
      setTemplatesError((e as Error).message);
    } finally {
      setTemplatesLoading(false);
    }
  }

  async function openUrl(nextUrl: string) {
    await nativeCall("openUrl", { url: nextUrl });
  }

  function sleep(ms: number) {
    return new Promise<void>((resolve) => window.setTimeout(resolve, ms));
  }

  class OpCancelledError extends Error {
    constructor() {
      super("Operation cancelled");
      this.name = "OpCancelledError";
    }
  }

  class OpTimedOutError extends Error {
    opId: string;
    lastStatus: OpStatusResponse | null;
    constructor(opId: string, lastStatus: OpStatusResponse | null, msg?: string) {
      super(msg || `Operation timed out (op_id=${opId})`);
      this.name = "OpTimedOutError";
      this.opId = opId;
      this.lastStatus = lastStatus;
    }
  }

  async function copyDiagnostics(kind: "freeze" | "reindex", payload: any) {
    // Best-effort diagnostics that work even when DevTools is gated.
    let tail: any = null;
    try {
      tail = await nativeCall<any>("tailLogs", {
        max_lines: 250,
        filter: kind === "freeze" ? "Freeze" : "Reindex"
      });
    } catch {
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

  async function waitForOp(
    opId: string,
    onUpdate: (st: OpStatusResponse) => void,
    opts?: {
      timeoutMs?: number;
      pollMs?: number;
      shouldAbort?: () => boolean;
    }
  ): Promise<OpStatusResponse> {
    const timeoutMs = opts?.timeoutMs ?? 30_000;
    const pollMs = opts?.pollMs ?? 250;
    const shouldAbort = opts?.shouldAbort;
    const deadline = Date.now() + timeoutMs;
    let last: OpStatusResponse | null = null;
    while (Date.now() < deadline) {
      if (shouldAbort && shouldAbort()) {
        throw new OpCancelledError();
      }
      const st = await nativeCall<OpStatusResponse>("workspace.getOpStatus", { op_id: opId });
      last = st;
      onUpdate(st);
      if (st.state === "success" || st.state === "failed") {
        return st;
      }
      await sleep(pollMs);
    }
    throw new OpTimedOutError(opId, last);
  }

  const freezeRunRef = React.useRef<number>(0);
  const [freezeTimedOut, setFreezeTimedOut] = useState<boolean>(false);
  const [freezeLastOpId, setFreezeLastOpId] = useState<string>("");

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
      const start = await nativeCall<{ ok: boolean; op_id: string }>(
        "workspace.freezeNow",
        snapshotNote ? { note: snapshotNote } : {}
      );
      setFreezeLastOpId(start.op_id);
      const final = await waitForOp(
        start.op_id,
        (st) => {
          if (freezeRunRef.current === runToken) {
            setFreezeOp(st);
          }
        },
        {
          timeoutMs: 30_000,
          pollMs: 250,
          shouldAbort: () => freezeRunRef.current !== runToken
        }
      );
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
    } catch (e) {
      if (e instanceof OpCancelledError) {
        // user closed the modal; do not show as error
      } else if (e instanceof OpTimedOutError) {
        setFreezeTimedOut(true);
        setSnapshotError(
          "Freeze is taking longer than expected. You can close this dialog, retry, or copy diagnostics."
        );
      } else {
        setSnapshotError((e as Error).message);
      }
    } finally {
      if (freezeRunRef.current === runToken) {
        setSnapshotBusy(false);
      }
    }
  }

  async function restoreSnapshot(snapshotId: string) {
    if (!snapshotId) return;
    setRestoreBusy(true);
    setRestoreError("");
    try {
      const resp = await nativeCall<any>("workspace.restoreSnapshot", {
        snapshot_id: snapshotId
      });
      setRestoreResult(resp);
      setLastRestoreAt(Date.now());
      setLastRestoreId(snapshotId);
    } catch (e) {
      setRestoreError((e as Error).message);
      setRestoreResult(null);
    } finally {
      setRestoreBusy(false);
    }
  }

  async function refreshSnapshots() {
    setSnapshotLoading(true);
    setSnapshotListError("");
    try {
      const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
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
    } catch (e) {
      setSnapshotListError((e as Error).message);
    } finally {
      setSnapshotLoading(false);
    }
  }

  async function pinSnapshot(snapshotId: string, pinned: boolean) {
    if (!snapshotId) return;
    setSnapshotListError("");
    try {
      await nativeCall("workspace.pinSnapshot", { snapshot_id: snapshotId, pinned });
      await refreshSnapshots();
    } catch (e) {
      setSnapshotListError((e as Error).message);
    }
  }

  async function deleteSnapshot(snapshotId: string, pinned: boolean) {
    if (!snapshotId) return;
    if (pinned && !window.confirm("This snapshot is pinned. Delete anyway?")) {
      return;
    }
    setSnapshotListError("");
    try {
      await nativeCall("workspace.deleteSnapshot", { snapshot_id: snapshotId });
      await refreshSnapshots();
    } catch (e) {
      setSnapshotListError((e as Error).message);
    }
  }

  async function runAdapter(startUrl: string) {
    const r = await nativeCall("runAdapter", { adapter_id: "demo-site", start_url: startUrl });
    setLastAdapterStartUrl(startUrl);
    setAdapterRunObj(r);
    setAdapterRunJson(JSON.stringify(r, null, 2));
  }

  async function applyRebuildChoice(c: any) {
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

  async function refreshWorkspaceView(viewId?: string) {
    const targetViewId = viewId || workspaceViewId;
    if (!targetViewId) return;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    try {
      const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
        view_id: targetViewId
      });
      setWorkspaceColumns(resp.columns ?? []);
      setWorkspaceRows(resp.rows ?? []);
      setWorkspaceNextCursor(resp.next_cursor ?? null);
      setSelectedRowId("");
      setSelectedPageId("");
      setRunDetail(null);
    } catch (e) {
      setWorkspaceError((e as Error).message);
    } finally {
      setWorkspaceLoading(false);
    }
  }

  async function loadMoreWorkspaceRows() {
    if (!workspaceViewId || !workspaceNextCursor) return;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    try {
      const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
        view_id: workspaceViewId,
        cursor: workspaceNextCursor
      });
      setWorkspaceRows((prev) => [...prev, ...(resp.rows ?? [])]);
      setWorkspaceNextCursor(resp.next_cursor ?? null);
    } catch (e) {
      setWorkspaceError((e as Error).message);
    } finally {
      setWorkspaceLoading(false);
    }
  }

  const reindexRunRef = React.useRef<number>(0);
  const [reindexTimedOut, setReindexTimedOut] = useState<boolean>(false);
  const [reindexLastOpId, setReindexLastOpId] = useState<string>("");

  async function requestReindex() {
    const runToken = ++reindexRunRef.current;
    setWorkspaceError("");
    setReindexOp(null);
    setReindexTimedOut(false);
    setReindexLastOpId("");
    setReindexBusy(true);
    try {
      const start = await nativeCall<{ ok: boolean; op_id: string }>("workspace.reindexLogs", {
        from_beginning: reindexFromBeginning
      });
      setReindexLastOpId(start.op_id);
      const final = await waitForOp(
        start.op_id,
        (st) => {
          if (reindexRunRef.current === runToken) {
            setReindexOp(st);
          }
        },
        {
          timeoutMs: 30_000,
          pollMs: 250,
          shouldAbort: () => reindexRunRef.current !== runToken
        }
      );
      if (final.state !== "success") {
        const msg = final.error || final.message || "Reindex failed";
        throw new Error(msg);
      }
    } catch (e) {
      if (e instanceof OpTimedOutError) {
        setReindexTimedOut(true);
        setWorkspaceError(
          "Reindex is taking longer than expected. You can keep using the app, retry, or copy diagnostics."
        );
      } else if (e instanceof OpCancelledError) {
        // ignore
      } else {
        setWorkspaceError((e as Error).message);
      }
    } finally {
      if (reindexRunRef.current === runToken) {
        setReindexBusy(false);
      }
    }
  }

  async function reloadPageChildren() {
    if (!selectedPageId) return;
    setPageChildrenLoading(true);
    setPageChildrenError("");
    try {
      const resp = await nativeCall<{ ok: boolean; rows: BlockWithProperties[] }>(
        "workspace.listChildren",
        { parent_id: selectedPageId }
      );
      setPageChildren(resp.rows ?? []);
    } catch (e) {
      setPageChildrenError((e as Error).message);
    } finally {
      setPageChildrenLoading(false);
    }
  }

  async function savePageTitle() {
    if (!selectedPageId) return;
    setPageChildrenError("");
    try {
      await nativeCall("workspace.updateBlock", {
        block_id: selectedPageId,
        patch: { _title: makeTextProp(pageTitle) }
      });
      setWorkspaceRows((prev) =>
        prev.map((row) =>
          row.block_id === selectedPageId
            ? { ...row, values: { ...row.values, _title: pageTitle } }
            : row
        )
      );
    } catch (e) {
      setPageChildrenError((e as Error).message);
    }
  }

  function updateChildLocal(blockId: string, key: string, value: string) {
    setPageChildren((prev) =>
      prev.map((child) => {
        if (child.block.id !== blockId) return child;
        return {
          ...child,
          properties: { ...child.properties, [key]: makeTextProp(value) }
        };
      })
    );
  }

  async function saveChildProp(blockId: string, key: string, value: string) {
    try {
      await nativeCall("workspace.updateBlock", {
        block_id: blockId,
        patch: { [key]: makeTextProp(value) }
      });
    } catch (e) {
      setPageChildrenError((e as Error).message);
    }
  }

  async function copyBlockId(blockId: string) {
    try {
      await navigator.clipboard.writeText(blockId);
    } catch {
    }
  }

  async function loadSystemBlock(blockId: string) {
    if (systemBlockDetails[blockId]?.loading || systemBlockDetails[blockId]?.data) {
      return;
    }
    setSystemBlockDetails((prev) => ({
      ...prev,
      [blockId]: { loading: true }
    }));
    try {
      const resp = await nativeCall<BlockDetailResponse>("workspace.getBlock", {
        block_id: blockId
      });
      setSystemBlockDetails((prev) => ({
        ...prev,
        [blockId]: { loading: false, data: { block: resp.block, properties: resp.properties } }
      }));
    } catch (e) {
      setSystemBlockDetails((prev) => ({
        ...prev,
        [blockId]: { loading: false, error: (e as Error).message }
      }));
    }
  }

  async function addChildBlock(type: "paragraph" | "code") {
    if (!selectedPageId) return;
    const props: Record<string, PropertyValue> = {};
    if (type === "paragraph") {
      props.text = makeTextProp("");
    } else {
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
    } catch (e) {
      setPageChildrenError((e as Error).message);
    }
  }

  async function moveChildBlock(blockId: string, newIndex: number) {
    if (!selectedPageId) return;
    setPageChildrenError("");
    try {
      await nativeCall("workspace.moveChildBlock", {
        parent_id: selectedPageId,
        block_id: blockId,
        new_index: newIndex
      });
      await reloadPageChildren();
    } catch (e) {
      setPageChildrenError((e as Error).message);
    }
  }

  async function deleteChildBlock(blockId: string) {
    setPageChildrenError("");
    try {
      await nativeCall("workspace.deleteBlock", { block_id: blockId, cascade: true });
      await reloadPageChildren();
    } catch (e) {
      setPageChildrenError((e as Error).message);
    }
  }

  async function loadMoreEvents() {
    if (!selectedRowId || !runDetail?.events_next_cursor) return;
    setRunDetailLoading(true);
    setRunDetailError("");
    try {
      const resp = await nativeCall<RunDetailResponse>("workspace.getRunDetail", {
        run_id: selectedRowId,
        events_limit: 100,
        events_cursor: runDetail.events_next_cursor
      });
      setRunDetail((prev) => {
        if (!prev) return resp;
        return {
          ...prev,
          events: [...prev.events, ...(resp.events ?? [])],
          events_next_cursor: resp.events_next_cursor ?? null
        };
      });
    } catch (e) {
      setRunDetailError((e as Error).message);
    } finally {
      setRunDetailLoading(false);
    }
  }

  async function loadEventPayload(eventId: string) {
    setSelectedEventId(eventId);
    setEventPayloadLoading(true);
    setEventPayloadError("");
    try {
      const resp = await nativeCall<LogEventPayloadResponse>(
        "workspace.getLogEventPayload",
        {
          event_id: eventId
        }
      );
      setEventPayload(resp);
    } catch (e) {
      setEventPayload(null);
      setEventPayloadError((e as Error).message);
    } finally {
      setEventPayloadLoading(false);
    }
  }

  return (
    <div className="app">
      <div className="app-header">
        <div className="brand">
          <div className="brand-title">Integritellent</div>
          <div className="brand-subtitle">Public v0</div>
        </div>
        <div className="main-nav">
          {tabs.map((t) => (
            <button
              key={t}
              className={`nav-button ${t === activeTab ? "active" : ""}`}
              onClick={() => setActiveTab(t)}
            >
              {t}
            </button>
          ))}
        </div>
        <div className="header-meta">
          {effectiveDeveloperMode ? <span className="dev-pill">Developer</span> : null}
        </div>
      </div>
      <div className="content">{tabContent}</div>
      {snapshotModalOpen ? (
        <div className="modal-backdrop">
          <div className="modal">
            <div className="modal-title">Freeze Snapshot</div>
            <div className="muted" style={{ marginTop: 6 }}>
              Optional note to help identify this snapshot later.
            </div>
            {freezeOp ? (
              <div className="muted" style={{ marginTop: 6 }}>
                <div>
                  Status: <span className="mono">{freezeOp.state}</span>
                  {freezeOp.message ? ` · ${freezeOp.message}` : ""}
                </div>
              </div>
            ) : null}
            <textarea
              className="modal-textarea"
              placeholder="Note (optional)"
              value={snapshotNote}
              onChange={(e) => setSnapshotNote(e.target.value)}
            />
            <div className="modal-actions">
              <button onClick={cancelFreezeModal}>Cancel</button>
              <button onClick={() => void createSnapshot()} disabled={snapshotBusy}>
                {snapshotBusy ? "Freezing..." : "Freeze"}
              </button>
            </div>
            {snapshotError ? (
              <div className="muted" style={{ marginTop: 8 }}>
                <div>{snapshotError}</div>
                <div style={{ marginTop: 6 }}>
                  <button
                    onClick={() =>
                      void copyDiagnostics("freeze", {
                        op_id: freezeLastOpId,
                        note_len: snapshotNote.length,
                        timed_out: freezeTimedOut,
                        status: freezeOp
                      })
                    }
                  >
                    Copy diagnostics
                  </button>
                  {freezeTimedOut ? (
                    <button style={{ marginLeft: 8 }} onClick={() => void createSnapshot()}>
                      Retry
                    </button>
                  ) : null}
                </div>
              </div>
            ) : null}
          </div>
        </div>
      ) : null}
    </div>
  );
}
