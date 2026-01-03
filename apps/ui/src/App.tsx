import React, { useEffect, useState } from "react";
import { nativeCall } from "./lib/nativeBridge";
import "./styles/app.css";

type TabKey =
  | "Video"
  | "Doc"
  | "Web"
  | "Notes"
  | "Adapters"
  | "Workspace"
  | "Logs"
  | "Settings";

const tabs: TabKey[] = [
  "Video",
  "Doc",
  "Web",
  "Notes",
  "Adapters",
  "Workspace",
  "Logs",
  "Settings"
];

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
};

type BuildInfoResponse = {
  ok: boolean;
  app_version: string;
  commit: string;
  build_timestamp_utc: string;
  build_config: string;
  cef_version: string;
  db_schema_version: number;
  migrations_applied?: { version: number; applied_at_ms: number }[];
  paths?: {
    workspace_root?: string;
    workspace_db?: string;
    logs_dir?: string;
  };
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
  const lines = [
    `app_version: ${info.app_version || ""}`,
    `commit: ${info.commit || ""}`,
    `build_timestamp_utc: ${info.build_timestamp_utc || ""}`,
    `build_config: ${info.build_config || ""}`,
    `cef_version: ${info.cef_version || ""}`,
    `db_schema_version: ${info.db_schema_version ?? ""}`,
    `migrations_applied: ${migrations || "-"}`,
    `workspace_root: ${paths.workspace_root ?? ""}`,
    `workspace_db: ${paths.workspace_db ?? ""}`,
    `logs_dir: ${paths.logs_dir ?? ""}`
  ];
  return lines.join("\n");
}

export function App() {
  const [activeTab, setActiveTab] = useState<TabKey>("Web");
  const [url, setUrl] = useState("http://localhost:5174/?v=v1");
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
  const [reindexFromBeginning, setReindexFromBeginning] = useState<boolean>(false);
  const [indexerStatus, setIndexerStatus] = useState<IndexerStatusResponse | null>(null);
  const [indexerStatusError, setIndexerStatusError] = useState<string>("");
  const [pagesViewId, setPagesViewId] = useState<string>("");
  const [pagesColumns, setPagesColumns] = useState<string[]>([]);
  const [pagesRows, setPagesRows] = useState<QueryViewRow[]>([]);
  const [pagesLoading, setPagesLoading] = useState<boolean>(false);
  const [pagesError, setPagesError] = useState<string>("");
  const [selectedPageId, setSelectedPageId] = useState<string>("");
  const [pageTitle, setPageTitle] = useState<string>("");
  const [pageChildren, setPageChildren] = useState<BlockWithProperties[]>([]);
  const [pageChildrenLoading, setPageChildrenLoading] = useState<boolean>(false);
  const [pageChildrenError, setPageChildrenError] = useState<string>("");
  const [systemBlockExpanded, setSystemBlockExpanded] = useState<Record<string, boolean>>({});
  const [systemBlockDetails, setSystemBlockDetails] = useState<
    Record<string, { loading: boolean; error?: string; data?: BlockWithProperties }>
  >({});
  const [selectedRunId, setSelectedRunId] = useState<string>("");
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
  const workspaceRootId = "page_home";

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
    if (activeTab !== "Logs") return;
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
  }, [activeTab, logFilter]);

  useEffect(() => {
    if (activeTab !== "Settings") return;
    void refreshBuildInfo();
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
        setWorkspaceSchemas(schemaResp.rows ?? []);
        const runsSchema = schemaResp.rows?.find((row) => row.schema_id === "runs");
        if (!runsSchema) {
          throw new Error("runs schema not found");
        }
        const parsedSchema = parseSchemaJson(runsSchema.schema_json);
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
          schema_id: "runs"
        });
        if (!alive) return;
        setWorkspaceViews(viewsResp.rows ?? []);
        const defaultView =
          viewsResp.rows?.find((row) => row.view_id === "runs_all") ?? viewsResp.rows?.[0];
        if (!defaultView) {
          throw new Error("runs views not found");
        }
        setWorkspaceViewId(defaultView.view_id);
        setWorkspaceViewName(defaultView.name ?? defaultView.view_id);

        const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
          view_id: defaultView.view_id
        });
        if (!alive) return;
        setWorkspaceColumns(resp.columns ?? []);
        setWorkspaceRows(resp.rows ?? []);
        setWorkspaceNextCursor(resp.next_cursor ?? null);
      } catch (e) {
        if (alive) setWorkspaceError((e as Error).message);
      } finally {
        if (alive) setWorkspaceLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeTab]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
    let alive = true;
    setPagesLoading(true);
    setPagesError("");
    (async () => {
      try {
        const viewsResp = await nativeCall<ListViewsResponse>("workspace.listViews", {
          schema_id: "pages"
        });
        if (!alive) return;
        const defaultView =
          viewsResp.rows?.find((row) => row.view_id === "pages_all") ?? viewsResp.rows?.[0];
        if (!defaultView) {
          throw new Error("pages view not found");
        }
        setPagesViewId(defaultView.view_id);

        const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
          view_id: defaultView.view_id
        });
        if (!alive) return;
        setPagesColumns(resp.columns ?? []);
        setPagesRows(resp.rows ?? []);
        if (!selectedPageId && resp.rows?.length) {
          setSelectedPageId(resp.rows[0].block_id);
        }
      } catch (e) {
        if (alive) setPagesError((e as Error).message);
      } finally {
        if (alive) setPagesLoading(false);
      }
    })();
    return () => {
      alive = false;
    };
  }, [activeTab]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
    void refreshSnapshots();
  }, [activeTab]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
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
  }, [activeTab, selectedPageId, pagesRows]);

  useEffect(() => {
    setSystemBlockExpanded({});
    setSystemBlockDetails({});
  }, [selectedPageId]);

  useEffect(() => {
    if (activeTab !== "Workspace") return;
    if (!selectedRunId) return;
    let alive = true;
    setRunDetailLoading(true);
    setRunDetailError("");
    nativeCall<RunDetailResponse>("workspace.getRunDetail", {
      run_id: selectedRunId,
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
  }, [activeTab, selectedRunId]);

  const tabContent = (() => {
    switch (activeTab) {
      case "Web":
        return (
          <div className="card">
            <div>WebPanel 控制（MVP）</div>
            <div className="muted" style={{ marginTop: 6 }}>
              使用上方输入框与按钮把 URL 打开到右侧 WebPanel。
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
        );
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
        const indexerState =
          indexerStatus?.state ?? (indexerStatusError ? "error" : "unknown");
        const indexerLastIndex = indexerStatus?.last_index_time ?? 0;
        const indexerOffset = indexerStatus?.last_offset ?? 0;
        const indexerError = indexerStatusError || indexerStatus?.last_error || "";

        return (
          <div className="workspace-grid">
            {shareImportBanner ? (
              <div className="workspace-banner">
                <span>{shareImportBanner}</span>
                <button onClick={() => setShareImportBanner("")}>Dismiss</button>
              </div>
            ) : null}
            <div className="workspace-column">
              <div className="card">
                <div className="workspace-header">
                  <div>Snapshots</div>
                  <div className="spacer" />
                  <button
                    onClick={() => {
                      setSnapshotError("");
                      setSnapshotModalOpen(true);
                    }}
                    disabled={snapshotBusy}
                  >
                    {snapshotBusy ? "Freezing..." : "Freeze Snapshot"}
                  </button>
                  <button
                    onClick={() => void restoreSnapshot(snapshotLastId)}
                    disabled={!snapshotLastId || restoreBusy}
                  >
                    {restoreBusy ? "Restoring..." : "Restore Last"}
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
                {restoreError ? <div className="muted">{restoreError}</div> : null}
                {restoreResult ? (
                  <div className="muted" style={{ marginTop: 6 }}>
                    <div>
                      Restore:{" "}
                      {restoreResult.overall_ok ? "ok" : "check failures"}
                    </div>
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
                          <button onClick={() => void restoreSnapshot(row.block_id)}>
                            Restore
                          </button>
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
              <div className="card">
                <div className="workspace-header">
                  <div>Pages</div>
                  <div className="spacer" />
                  <button onClick={() => void refreshPages()} disabled={pagesLoading}>
                    Refresh
                  </button>
                </div>
                {pagesError ? <div className="muted">{pagesError}</div> : null}
                {pagesLoading ? <div className="muted">loading...</div> : null}
                <div className="pages-table">
                  <div className="pages-row pages-header" style={pageGridStyle}>
                    {pageColumns.map((column) => (
                      <div key={column} className="cell">
                        {columnLabel(column)}
                      </div>
                    ))}
                  </div>
                  {pagesRows.map((row) => (
                    <div
                      key={row.block_id}
                      className={`pages-row ${selectedPageId === row.block_id ? "active" : ""}`}
                      style={pageGridStyle}
                      onClick={() => setSelectedPageId(row.block_id)}
                    >
                      {pageColumns.map((column) => {
                        const rawValue = row.values?.[column];
                        const value =
                          column === "_title" && (rawValue === null || rawValue === undefined)
                            ? row.block_id
                            : rawValue;
                        return (
                          <div key={`${row.block_id}_${column}`} className="cell">
                            {formatViewValue(value)}
                          </div>
                        );
                      })}
                    </div>
                  ))}
                </div>
                {!pagesRows.length && !pagesLoading ? (
                  <div className="muted" style={{ marginTop: 8 }}>
                    No pages yet.
                  </div>
                ) : null}
              </div>

              <div className="card">
                <div className="workspace-header">
                <div>Runs</div>
                <span className="muted">{workspaceViewName}</span>
                <div className="spacer" />
                <label className="checkbox">
                  <input
                    type="checkbox"
                    checked={reindexFromBeginning}
                    onChange={(e) => setReindexFromBeginning(e.target.checked)}
                  />
                  <span>from beginning</span>
                </label>
                <button onClick={() => void requestReindex()} disabled={workspaceLoading}>
                  Reindex logs
                </button>
                <button onClick={() => void refreshRuns()} disabled={workspaceLoading}>
                  Refresh
                </button>
                  {workspaceNextCursor ? (
                    <button onClick={() => void loadMoreRuns()} disabled={workspaceLoading}>
                      Load more
                    </button>
                  ) : null}
                </div>
                {workspaceError ? <div className="muted">{workspaceError}</div> : null}
                {workspaceLoading ? <div className="muted">loading...</div> : null}
                <div className="runs-table">
                  <div className="runs-row runs-header" style={runGridStyle}>
                    {runColumns.map((column) => (
                      <div key={column} className="cell">
                        {columnLabel(column)}
                      </div>
                    ))}
                  </div>
                  {workspaceRows.map((row) => (
                    <div
                      key={row.block_id}
                      className={`runs-row ${selectedRunId === row.block_id ? "active" : ""}`}
                      style={runGridStyle}
                      onClick={() => setSelectedRunId(row.block_id)}
                    >
                      {runColumns.map((column) => {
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
                    No runs indexed yet.
                  </div>
                ) : null}
              </div>

              <div className="card">
                <div className="workspace-header">
                  <div>Indexer status</div>
                  <div className="spacer" />
                  <span className={`status-pill ${indexerState}`}>{indexerState}</span>
                </div>
                <div className="kv-grid indexer-grid">
                  <div className="kv">
                    <span className="muted">Last index</span>
                    <span>{formatTs(indexerLastIndex) || "-"}</span>
                  </div>
                  <div className="kv">
                    <span className="muted">Last offset</span>
                    <span>{indexerOffset}</span>
                  </div>
                </div>
                {indexerError ? (
                  <div className="muted" style={{ marginTop: 6 }}>
                    {indexerError}
                  </div>
                ) : null}
              </div>
            </div>

            <div className="workspace-column">
              <div className="card">
                <div className="workspace-header">
                  <div>Page editor</div>
                  <div className="spacer" />
                  {selectedPageId ? (
                    <span className="mono">{shortText(selectedPageId, 18)}</span>
                  ) : null}
                </div>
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
                    {pageChildrenError ? <div className="muted">{pageChildrenError}</div> : null}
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
                        const previewEntries = isSystem ? buildPreviewEntries(previewProps) : [];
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
                                    onClick={() => void moveChildBlock(child.block.id, index - 1)}
                                    disabled={index === 0 || pageChildrenLoading}
                                  >
                                    Up
                                  </button>
                                  <button
                                    onClick={() => void moveChildBlock(child.block.id, index + 1)}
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
                                      updateChildLocal(child.block.id, "text", e.target.value)
                                    }
                                    onBlur={(e) =>
                                      void saveChildProp(child.block.id, "text", e.target.value)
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
                                        updateChildLocal(child.block.id, "code", e.target.value)
                                      }
                                      onBlur={(e) =>
                                        void saveChildProp(child.block.id, "code", e.target.value)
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

              <div className="card">
                <div className="workspace-header">
                  <div>Run detail</div>
                  <div className="spacer" />
                  {selectedRunId ? (
                    <span className="mono">{shortText(selectedRunId, 18)}</span>
                  ) : null}
                </div>
                {!selectedRunId ? (
                  <div className="muted" style={{ marginTop: 6 }}>
                    Select a run to view details.
                  </div>
                ) : null}
                {runDetailLoading ? <div className="muted">loading...</div> : null}
                {runDetailError ? <div className="muted">{runDetailError}</div> : null}
                {selectedRunId && runDetail ? (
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
                                  <div className="muted">patch: {shortText(patch, 60)}</div>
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
                            className={`events-row ${
                              selectedEventId === event.event_id ? "active" : ""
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
              </div>
            </div>
          </div>
        );
      }
      case "Logs":
        return (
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
                waiting…
              </div>
            )}
          </div>
        );
      case "Settings": {
        const info = buildInfo;
        const migrations = info?.migrations_applied?.map((row) => row.version) ?? [];
        const migrationText = migrations.length ? migrations.join(", ") : "-";
        const aboutRows = [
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
          { label: "Workspace root", value: info?.paths?.workspace_root },
          { label: "Workspace DB", value: info?.paths?.workspace_db },
          { label: "Logs dir", value: info?.paths?.logs_dir }
        ];

        return (
          <div className="settings-grid">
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
          </div>
        );
      }
      default:
        return (
          <div className="card">
            <div>{activeTab}（占位）</div>
            <div className="muted" style={{ marginTop: 6 }}>
              MVP 将逐步接入 Adapter / REBUILD / Snapshot 等能力。
            </div>
          </div>
        );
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
    await nativeCall("shell.openFolder", { path: folder });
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
      const resp = await nativeCall<ShareExportResponse>("share.exportTemplate", params);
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
      await nativeCall("shell.openFolder", { path: folder });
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
      const resp = await nativeCall<ShareImportResponse>("share.importTemplate", {
        zip_path: pick.path
      });
      const entry = resp.entry_page_id ?? "";
      setShareImportBanner(
        "Imported template. No account/session data included. URLs are sanitized."
      );
      setActiveTab("Workspace");
      setSelectedRunId("");
      setSelectedEventId("");
      setRunDetail(null);
      setEventPayload(null);
      setSelectedPageId(entry);
    } catch (e) {
      setShareImportError((e as Error).message);
    } finally {
      setShareImporting(false);
    }
  }

  async function openUrl(nextUrl: string) {
    await nativeCall("openUrl", { url: nextUrl });
  }

  async function createSnapshot() {
    setSnapshotBusy(true);
    setSnapshotError("");
    try {
      const resp = await nativeCall<{ ok: boolean; snapshot_id?: string }>(
        "workspace.createSnapshot",
        snapshotNote ? { note: snapshotNote } : {}
      );
      setSnapshotLastId(resp.snapshot_id ?? "");
      await refreshSnapshots();
      setSnapshotModalOpen(false);
      setSnapshotNote("");
    } catch (e) {
      setSnapshotError((e as Error).message);
    } finally {
      setSnapshotBusy(false);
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
      setSnapshotRows(resp.rows ?? []);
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

  const rebuild = adapterRunObj?.payload?.status === "REBUILD" ? adapterRunObj.payload.rebuild : null;
  const rebuildCandidates: any[] = rebuild?.candidates ?? [];
  const rebuildRecommendations: any[] = rebuild?.recommendations ?? [];
  const reasonDetail = rebuild?.reason_detail ?? null;
  const partsMismatched: string[] = reasonDetail?.parts_mismatched ?? [];
  const partsMissing: string[] = reasonDetail?.parts_missing ?? [];
  const missingElements: string[] = reasonDetail?.missing_elements ?? [];
  const assertionsFailed: string[] = reasonDetail?.assertions_failed ?? [];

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

  async function refreshRuns() {
    if (!workspaceViewId) return;
    setWorkspaceLoading(true);
    setWorkspaceError("");
    try {
      const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
        view_id: workspaceViewId
      });
      setWorkspaceColumns(resp.columns ?? []);
      setWorkspaceRows(resp.rows ?? []);
      setWorkspaceNextCursor(resp.next_cursor ?? null);
    } catch (e) {
      setWorkspaceError((e as Error).message);
    } finally {
      setWorkspaceLoading(false);
    }
  }

  async function loadMoreRuns() {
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

  async function requestReindex() {
    setWorkspaceError("");
    try {
      await nativeCall("workspace.reindex", { from_beginning: reindexFromBeginning });
    } catch (e) {
      setWorkspaceError((e as Error).message);
    }
  }

  async function refreshPages() {
    if (!pagesViewId) return;
    setPagesLoading(true);
    setPagesError("");
    try {
      const resp = await nativeCall<QueryViewResponse>("workspace.queryView", {
        view_id: pagesViewId
      });
      setPagesColumns(resp.columns ?? []);
      setPagesRows(resp.rows ?? []);
    } catch (e) {
      setPagesError((e as Error).message);
    } finally {
      setPagesLoading(false);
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
      setPagesRows((prev) =>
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
    if (!selectedRunId || !runDetail?.events_next_cursor) return;
    setRunDetailLoading(true);
    setRunDetailError("");
    try {
      const resp = await nativeCall<RunDetailResponse>("workspace.getRunDetail", {
        run_id: selectedRunId,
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
      <div className="topbar">
        <input
          value={url}
          onChange={(e) => setUrl(e.target.value)}
          placeholder="https://example.com"
        />
        <button onClick={() => openUrl(url)}>打开 URL</button>
        <button onClick={() => openUrl("http://localhost:5174/?v=v1")}>Demo v1</button>
        <button onClick={() => openUrl("http://localhost:5174/?v=v2")}>Demo v2</button>
        <button onClick={() => runAdapter("http://localhost:5174/?v=v1")}>Run Adapter v1</button>
        <button onClick={() => runAdapter("http://localhost:5174/?v=v2")}>Run Adapter v2</button>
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
      <div className="tabs">
        {tabs.map((t) => (
          <div
            key={t}
            className={`tab ${t === activeTab ? "active" : ""}`}
            onClick={() => setActiveTab(t)}
          >
            {t}
          </div>
        ))}
      </div>
      <div className="content">
        <div className="card" style={{ marginBottom: 10 }}>
          <div>
            Native: <span className="mono">{nativeStatus}</span>
          </div>
        </div>
        {adapterRunJson ? (
          <div className="card" style={{ marginBottom: 10 }}>
            <div>runAdapter result</div>
            <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
              {adapterRunJson}
            </pre>
          </div>
        ) : null}
        {rebuild ? (
          <div className="card" style={{ marginBottom: 10 }}>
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
              <div className="muted" style={{ marginTop: 6, display: "flex", flexDirection: "column", gap: 4 }}>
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
              <div style={{ display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }}>
                <div className="muted">top recommendations</div>
                {rebuildRecommendations.slice(0, 10).map((c, idx) => (
                  <button key={`rec-${c.element_id ?? idx}`} onClick={() => applyRebuildChoice(c)}>
                    {c.role} — {c.name} (score {c.score_total?.toFixed?.(2) ?? c.score_total})
                  </button>
                ))}
              </div>
            ) : null}
            <div style={{ display: "flex", flexDirection: "column", gap: 6, marginTop: 10 }}>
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
                    {c.role} — {c.name}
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
        {tabContent}
      </div>
      {snapshotModalOpen ? (
        <div className="modal-backdrop">
          <div className="modal">
            <div className="modal-title">Freeze Snapshot</div>
            <div className="muted" style={{ marginTop: 6 }}>
              Optional note to help identify this snapshot later.
            </div>
            <textarea
              className="modal-textarea"
              placeholder="Note (optional)"
              value={snapshotNote}
              onChange={(e) => setSnapshotNote(e.target.value)}
            />
            <div className="modal-actions">
              <button
                onClick={() => {
                  setSnapshotModalOpen(false);
                  setSnapshotNote("");
                }}
                disabled={snapshotBusy}
              >
                Cancel
              </button>
              <button onClick={() => void createSnapshot()} disabled={snapshotBusy}>
                {snapshotBusy ? "Saving..." : "Save Snapshot"}
              </button>
            </div>
          </div>
        </div>
      ) : null}
    </div>
  );
}
