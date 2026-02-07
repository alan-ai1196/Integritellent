import React, { useEffect, useMemo, useState } from "react";
import {
  applySearchEngineTemplate,
  buildNavigationQuery,
  DEFAULT_MAX_QUERY_CHARS,
  DEFAULT_SEARCH_ENGINE_URL_TEMPLATE,
  isLikelyUrlInput,
  rankDockMatches,
  SEARCH_ENGINE_PRESETS,
  type LinkOpenMode,
} from "./dock/commandDock";
import {
  createDesktopCamera,
  panDesktopCamera,
  worldToScreen,
  zoomDesktopCameraAt,
  type DesktopCameraState,
} from "./desktop/camera";
import {
  isBlankDesktopPress,
  type HitEdge,
  type HitIcon,
  type HitPane,
} from "./desktop/hitTest";
import { nativeCall } from "./lib/nativeBridge";
import { renderInternalPane } from "./routing/internalPages";
import { isWebPaneRoute, parsePaneUrl } from "./routing/paneUrl";
import {
  buildPluginPaneUrl,
  renderPluginPane,
  type PluginManifestMeta,
  type PluginMenuItemMeta,
} from "./routing/pluginRegistry";
import {
  createTranslator,
  DEFAULT_LOCALE,
  normalizeLocale,
  SUPPORTED_LOCALES,
  type AppLocale,
} from "./i18n";
import "./styles/app.css";

type SectionKey = "Workbench" | "Home" | "Workspace" | "Timeline" | "Templates" | "Settings";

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

type ShareDefaults = {
  include_urls: boolean;
  include_scroll: boolean;
  include_screenshot: boolean;
  include_mhtml: boolean;
};

type TemplateIncludes = {
  urls: boolean;
  scroll: boolean;
  screenshot: boolean;
  mhtml: boolean;
};

type ShareExportResponse = {
  ok: boolean;
  output_dir?: string;
  zip_path?: string;
  readme_path?: string;
  share_card_path?: string;
  share_card_text?: string;
};

type ShareImportResponse = {
  ok: boolean;
  workspace_id?: string;
  workspace_root?: string;
  imported_content_types?: string[];
};

type ShareImportOptions = {
  selectedContentTypes: string[];
  workspaceConflictPolicy: "copy" | "overwrite";
  envConflictPolicy: "copy" | "overwrite";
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

type SettingsSection =
  | "About"
  | "Support"
  | "Share Defaults"
  | "Privacy"
  | "Developer"
  | "Plugins";

type WorkbenchWorkspace = {
  workspace_id: string;
  name: string;
  created_at_ms: number;
  updated_at_ms: number;
  last_opened_at_ms: number;
  is_default: boolean;
  layout_version?: string | null;
  ui_prefs?: Record<string, any> | null;
};

type WorkbenchTab = {
  tab_id: string;
  workspace_id: string;
  title_last: string;
  url_last: string;
  color: string;
  resume_state: string;
  last_scroll?: Record<string, any> | null;
  offline_artifacts?: Record<string, any> | null;
  position: number;
};

type WorkbenchPane = {
  pane_id: string;
  workspace_id: string;
  tab_id: string;
  note?: string | null;
  x: number;
  y: number;
  w: number;
  h: number;
  z_index: number;
  is_focused: boolean;
};

type DesktopEdge = {
  edge_id: string;
  workspace_id: string;
  from_node_id: string;
  to_node_id: string;
  relation_type: string;
  label?: string | null;
  source_url?: string | null;
  source_anchor_text?: string | null;
  weakened: boolean;
  broken: boolean;
  created_at_ms: number;
  updated_at_ms: number;
};

type EnvironmentRow = {
  env_id: string;
  name: string;
  is_default: boolean;
  metadata?: Record<string, any> | null;
  created_at_ms: number;
  updated_at_ms: number;
};

type PaneEnvironmentBinding = {
  pane_id: string;
  env_id: string;
  created_at_ms: number;
  updated_at_ms: number;
};

type EnvStateResponse = {
  ok: boolean;
  default_env_id?: string | null;
  environments?: EnvironmentRow[];
  pane_env_bindings?: PaneEnvironmentBinding[];
};

type DesktopNode = {
  node_id: string;
  workspace_id: string;
  node_type: string;
  state: string;
  title?: string | null;
  url?: string | null;
  note?: string | null;
  color?: string | null;
  quick_resume_enabled?: boolean;
  resume_state?: string | null;
  last_scroll?: Record<string, any> | null;
  offline_artifacts?: Record<string, any> | null;
  parent_node_id?: string | null;
  x: number;
  y: number;
  w: number;
  h: number;
  z_index: number;
  is_focused: boolean;
  source_tab_id?: string | null;
  created_at_ms: number;
  updated_at_ms: number;
};

type VNextStateResponse = {
  ok: boolean;
  workspace_id?: string;
  nodes?: DesktopNode[];
  edges?: DesktopEdge[];
};

type LivePaneState = {
  attached: boolean;
  pane_id: string | null;
  tab_id: string | null;
  url: string;
  title: string;
  can_back: boolean;
  can_forward: boolean;
  loading: boolean;
  attached_count: number;
  attach_generation: number;
};

type LiveStateResponse = {
  ok: boolean;
  state?: LivePaneState;
  states?: LivePaneState[];
};

type PaneDragState = {
  pane_id: string;
  mode: "move" | "resize";
  startMouseX: number;
  startMouseY: number;
  startX: number;
  startY: number;
  startW: number;
  startH: number;
  lastX: number;
  lastY: number;
  lastW: number;
  lastH: number;
};

type DesktopPanState = {
  startMouseX: number;
  startMouseY: number;
  startCameraX: number;
  startCameraY: number;
};

type PaneHeaderEdit =
  | { kind: "none" }
  | { kind: "address"; pane_id: string; value: string }
  | { kind: "note"; pane_id: string; value: string };

type TabTitleEdit = {
  tab_id: string;
  value: string;
  original: string;
};

type WorkbenchStateResponse = {
  ok: boolean;
  workspaces?: WorkbenchWorkspace[];
  workspace?: WorkbenchWorkspace | null;
  active_workspace_id?: string | null;
  tabs?: WorkbenchTab[];
  panes?: WorkbenchPane[];
  active_tab_id?: string | null;
  live?: LivePaneState[] | null;
};

type RenderBackend = "auto" | "gl" | "d3d11" | "d3d11on12";

function isRenderBackend(value: any): value is RenderBackend {
  return (
    value === "auto" ||
    value === "gl" ||
    value === "d3d11" ||
    value === "d3d11on12"
  );
}

type UiSettingsResponse = {
  ok: boolean;
  settings_schema_version?: number;
  locale?: string;
  supported_locales?: string[];
  developer_mode?: boolean;
  dev_ui_forced?: boolean;
  offline_cache_max_mhtml_mb?: number;
  share_defaults?: ShareDefaults;
  share_sensitive_prompt_ack?: boolean;
  search_engine_url_template?: string;
  max_query_chars?: number;
  link_open_mode?: LinkOpenMode;
  dock_mru?: string[];

  // Graphics / rendering
  render_backend?: RenderBackend;            // persisted preference
  render_auto_fallback?: boolean;            // persisted toggle
  render_effective?: string;                 // effective backend this run
  render_recommended?: string;               // what native thinks is best on this machine
  render_dx12_available?: boolean;           // capability probe
  render_fallback_applied?: boolean;         // whether fallback happened
  render_fallback_reason?: string;           // why fallback happened
  storage_governance?: StorageGovernanceSettings;
  storage_usage?: StorageUsageState;
};

type StorageGovernanceSettings = {
  global_limit_bytes?: number;
  gc_interval_hours?: number;
  silent_gc?: boolean;
  degraded_mode?: boolean;
  limits?: Record<string, number>;
  scopes?: Record<string, number>;
};

type StorageUsageState = {
  total_bytes?: number;
  categories?: Record<string, number>;
};

type StorageGcCandidate = {
  category: string;
  path: string;
  bytes: number;
};

type StorageGovernanceResponse = {
  ok: boolean;
  storage_governance?: StorageGovernanceSettings;
  usage?: StorageUsageState;
  over_quota?: boolean;
  bytes_to_free?: number;
  degraded_mode?: boolean;
  candidates?: StorageGcCandidate[];
  applied?: boolean;
  ignored?: boolean;
  deleted_entries?: number;
  freed_bytes?: number;
};

type PluginListResponse = {
  ok: boolean;
  warning?: string;
  plugins?: PluginManifestMeta[];
};

type PluginSettingsResponse = {
  ok: boolean;
  plugin_id: string;
  schema_version: number;
  values?: Record<string, any>;
};


type PanePreviewMode = "screenshot" | "offline";

type DockCommand = {
  id: string;
  label: string;
  matchText?: string;
  run: () => Promise<void>;
};

type OfflineCacheUiState = {
  op_id: string;
  tab_id: string;
  reason: string;
  state: "running" | "success" | "failed" | "canceled" | "timeout";
  status: OpStatusResponse | null;
  error?: string;
};

type TemplateEntry = {
  id: string;
  name: string;
  description?: string;
  tab_count?: number;
  pane_count?: number;
  included?: TemplateIncludes;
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

function formatBytes(value: number): string {
  if (!Number.isFinite(value) || value <= 0) return "0 B";
  const units = ["B", "KB", "MB", "GB", "TB"];
  let size = value;
  let idx = 0;
  while (size >= 1024 && idx < units.length - 1) {
    size /= 1024;
    idx += 1;
  }
  const rounded = size >= 10 || idx === 0 ? size.toFixed(0) : size.toFixed(1);
  return `${rounded} ${units[idx]}`;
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

function formatRelativeMinutes(ms?: number | null) {
  if (!ms) return "";
  const diffMs = Date.now() - ms;
  const diffMin = Math.max(0, Math.floor(diffMs / 60000));
  if (diffMin < 1) return "just now";
  if (diffMin === 1) return "1 min ago";
  if (diffMin < 60) return `${diffMin} min ago`;
  const diffHour = Math.floor(diffMin / 60);
  if (diffHour === 1) return "1 hour ago";
  if (diffHour < 24) return `${diffHour} hours ago`;
  const diffDay = Math.floor(diffHour / 24);
  if (diffDay === 1) return "1 day ago";
  return `${diffDay} days ago`;
}

function shortText(value: string, max = 32) {
  if (value.length <= max) return value;
  return `${value.slice(0, max - 3)}...`;
}

function normalizeUrlInput(raw: string) {
  const trimmed = raw.trim();
  if (!trimmed) return "";
  if (/^[a-zA-Z][a-zA-Z0-9+.-]*:/.test(trimmed)) {
    return trimmed;
  }
  return `https://${trimmed}`;
}

function parseNavigablePaneRoute(raw: string) {
  const direct = parsePaneUrl(raw);
  if (direct.kind !== "invalid") {
    return direct;
  }
  const normalized = normalizeUrlInput(raw);
  return parsePaneUrl(normalized);
}

function templateIncludesLabel(entry: TemplateEntry) {
  const included = entry.included;
  if (!included) return "none";
  const labels: string[] = [];
  if (included.urls) labels.push("URLs");
  if (included.scroll) labels.push("scroll");
  if (included.screenshot) labels.push("screenshots");
  if (included.mhtml) labels.push("MHTML");
  return labels.length ? labels.join(", ") : "none";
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
  const [activeSection, setActiveSection] = useState<SectionKey>("Workbench");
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
  const [reindexTimedOut, setReindexTimedOut] = useState<boolean>(false);
  const [reindexLastOpId, setReindexLastOpId] = useState<string>("");
  const reindexRunRef = React.useRef<number>(0);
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
  const [shareIncludeUrls, setShareIncludeUrls] = useState<boolean>(false);
  const [shareIncludeScroll, setShareIncludeScroll] = useState<boolean>(false);
  const [shareIncludeScreenshot, setShareIncludeScreenshot] = useState<boolean>(false);
  const [shareIncludeMhtml, setShareIncludeMhtml] = useState<boolean>(false);
  const [shareSensitivePromptAck, setShareSensitivePromptAck] = useState<boolean>(false);
  const [shareSensitivePromptOpen, setShareSensitivePromptOpen] =
    useState<boolean>(false);
  const [shareSensitivePromptDontAsk, setShareSensitivePromptDontAsk] =
    useState<boolean>(false);
  const [sharePendingToggle, setSharePendingToggle] = useState<{
    key: keyof ShareDefaults;
    value: boolean;
  } | null>(null);
  const [templatesBuiltIn, setTemplatesBuiltIn] = useState<TemplateEntry[]>([]);
  const [templatesUser, setTemplatesUser] = useState<TemplateEntry[]>([]);
  const [templatesLoading, setTemplatesLoading] = useState<boolean>(false);
  const [templatesError, setTemplatesError] = useState<string>("");
  const [lastRestoreAt, setLastRestoreAt] = useState<number | null>(null);
  const [lastRestoreId, setLastRestoreId] = useState<string>("");
  const [workbenchLoading, setWorkbenchLoading] = useState<boolean>(false);
  const [workbenchError, setWorkbenchError] = useState<string>("");
  const [workspaces, setWorkspaces] = useState<WorkbenchWorkspace[]>([]);
  const [activeWorkspaceId, setActiveWorkspaceId] = useState<string>("");
  const [workbenchTabs, setWorkbenchTabs] = useState<WorkbenchTab[]>([]);
  const [workbenchPanes, setWorkbenchPanes] = useState<WorkbenchPane[]>([]);
  const [desktopNodes, setDesktopNodes] = useState<DesktopNode[]>([]);
  const [desktopEdges, setDesktopEdges] = useState<DesktopEdge[]>([]);
  const [environments, setEnvironments] = useState<EnvironmentRow[]>([]);
  const [defaultEnvId, setDefaultEnvId] = useState<string>("env_default");
  const [paneEnvBindings, setPaneEnvBindings] = useState<Record<string, string>>({});
  const [desktopCamera, setDesktopCamera] = useState<DesktopCameraState>(() =>
    createDesktopCamera()
  );
  const [desktopPanActive, setDesktopPanActive] = useState<boolean>(false);
  const [paneAutoLiveDisabled, setPaneAutoLiveDisabled] = useState<Record<string, boolean>>({});
  const [paneIconMenu, setPaneIconMenu] = useState<{
    paneId: string;
    state: "minimized" | "closed";
    x: number;
    y: number;
  } | null>(null);
  const [activeTabId, setActiveTabId] = useState<string>("");
  const [workspaceSearch, setWorkspaceSearch] = useState<string>("");
  const [workspaceActionError, setWorkspaceActionError] = useState<string>("");
  const [workspaceCreating, setWorkspaceCreating] = useState<boolean>(false);
  const [draggingTabId, setDraggingTabId] = useState<string | null>(null);
  const [tabDropTargetId, setTabDropTargetId] = useState<string | null>(null);
  const [paneHeaderEdit, setPaneHeaderEdit] = useState<PaneHeaderEdit>({ kind: "none" });
  const [tabTitleEdit, setTabTitleEdit] = useState<TabTitleEdit | null>(null);
  const tabTitleEditRef = React.useRef<TabTitleEdit | null>(null);
  const tabTitleEditInputRef = React.useRef<HTMLInputElement | null>(null);
  const [sidebarSectionsOpen, setSidebarSectionsOpen] = useState<Record<string, boolean>>({
    workbench: true,
    tabs: true,
    timeline: true,
    templates: true
  });
  const [liveStates, setLiveStates] = useState<Record<string, LivePaneState>>({});
  const [liveError, setLiveError] = useState<string>("");
  const [offlineCacheState, setOfflineCacheState] = useState<OfflineCacheUiState | null>(
    null
  );
  const [offlineCacheMaxMb, setOfflineCacheMaxMb] = useState<number>(50);
  const [offlineCacheMaxMbDraft, setOfflineCacheMaxMbDraft] =
    useState<string>("50");
  // Graphics / rendering settings (persisted) + runtime status
  const [renderBackend, setRenderBackend] = useState<RenderBackend>("auto");
  const [renderAutoFallback, setRenderAutoFallback] = useState<boolean>(true);
  const [renderEffective, setRenderEffective] = useState<string>("");
  const [renderRecommended, setRenderRecommended] = useState<string>("");
  const [renderDx12Available, setRenderDx12Available] = useState<boolean | null>(null);
  const [renderFallbackApplied, setRenderFallbackApplied] = useState<boolean>(false);
  const [renderFallbackReason, setRenderFallbackReason] = useState<string>("");
  const [renderRestartNeeded, setRenderRestartNeeded] = useState<boolean>(false);
  const [settingsSchemaVersion, setSettingsSchemaVersion] = useState<number>(0);
  const [uiLocale, setUiLocale] = useState<AppLocale>(DEFAULT_LOCALE);
  const [supportedLocales, setSupportedLocales] = useState<AppLocale[]>([...SUPPORTED_LOCALES]);
  const [localeRestartNeeded, setLocaleRestartNeeded] = useState<boolean>(false);
  const [searchEngineUrlTemplate, setSearchEngineUrlTemplate] = useState<string>(
    DEFAULT_SEARCH_ENGINE_URL_TEMPLATE
  );
  const [maxQueryChars, setMaxQueryChars] = useState<number>(DEFAULT_MAX_QUERY_CHARS);
  const [linkOpenMode, setLinkOpenMode] = useState<LinkOpenMode>("child");
  const [dockMru, setDockMru] = useState<string[]>([]);
  const [dockOpen, setDockOpen] = useState<boolean>(false);
  const [dockQuery, setDockQuery] = useState<string>("");
  const [dockActiveIndex, setDockActiveIndex] = useState<number>(0);
  const [dockNotice, setDockNotice] = useState<string>("");
  const [dockTruncateNoticeShown, setDockTruncateNoticeShown] = useState<boolean>(false);
  const [plugins, setPlugins] = useState<PluginManifestMeta[]>([]);
  const [pluginSettingsById, setPluginSettingsById] =
    useState<Record<string, Record<string, any>>>({});
  const [pluginWarning, setPluginWarning] = useState<string>("");
  const [storageGovernance, setStorageGovernance] = useState<StorageGovernanceSettings | null>(null);
  const [storageUsage, setStorageUsage] = useState<StorageUsageState | null>(null);
  const [storageCandidates, setStorageCandidates] = useState<StorageGcCandidate[]>([]);
  const [storageOverQuota, setStorageOverQuota] = useState<boolean>(false);
  const [storageBusy, setStorageBusy] = useState<boolean>(false);
  const [storageError, setStorageError] = useState<string>("");
  const [storageGlobalLimitMbDraft, setStorageGlobalLimitMbDraft] = useState<string>("2048");
  const [storageGcIntervalHoursDraft, setStorageGcIntervalHoursDraft] = useState<string>("24");
  const t = useMemo(() => createTranslator(uiLocale), [uiLocale]);

  const [panePreviewModes, setPanePreviewModes] = useState<
    Record<string, PanePreviewMode>
  >({});
  const [maximizedPanes, setMaximizedPanes] = useState<
    Record<string, { x: number; y: number; w: number; h: number }>
  >({});
  const workspaceRootId = "page_home";
  const effectiveDeveloperMode = developerMode || developerModeForced;
  const settingsTabs: SettingsSection[] = [
    "About",
    "Support",
    "Share Defaults",
    "Privacy",
    "Developer",
    "Plugins"
  ];
  const settingsLabels: Record<SettingsSection, string> = {
    About: "About",
    Support: "Support Bundle",
    "Share Defaults": "Share Defaults",
    Privacy: "Privacy",
    Developer: "Developer",
    Plugins: "Plugins"
  };
  const storageCategoryUsage = storageUsage?.categories ?? {};
  const storageTotalBytes =
    typeof storageUsage?.total_bytes === "number" ? storageUsage.total_bytes : 0;
  const storageCategoryEntries = Object.entries(storageCategoryUsage).sort(
    (a, b) => b[1] - a[1]
  );
  const storagePieColors = [
    "#0f766e",
    "#f59e0b",
    "#2563eb",
    "#dc2626",
    "#7c3aed",
    "#0891b2",
    "#84cc16",
    "#f97316",
    "#4f46e5",
    "#16a34a"
  ];
  const storagePieSegments: string[] = [];
  let storagePieCursor = 0;
  storageCategoryEntries.forEach(([_, bytes], idx) => {
    if (storageTotalBytes <= 0) return;
    const pct = Math.max(0, (bytes / storageTotalBytes) * 100);
    if (pct <= 0) return;
    const start = storagePieCursor;
    const end = Math.min(100, storagePieCursor + pct);
    storagePieCursor = end;
    storagePieSegments.push(
      `${storagePieColors[idx % storagePieColors.length]} ${start}% ${end}%`
    );
  });
  const storagePieBackground = storagePieSegments.length
    ? `conic-gradient(${storagePieSegments.join(", ")})`
    : "conic-gradient(#d1d5db 0% 100%)";
  const activeWorkspace = workspaces.find(
    (workspace) => workspace.workspace_id === activeWorkspaceId
  );
  const sortedWorkbenchTabs = [...workbenchTabs].sort((a, b) => a.position - b.position);
  const sortedWorkbenchPanes = [...workbenchPanes].sort((a, b) => a.z_index - b.z_index);
  const paneLifecycleStateById = new Map<string, "open" | "minimized" | "closed">();
  for (const node of desktopNodes) {
    if (node.node_type !== "pane") continue;
    const normalizedState =
      node.state === "minimized" || node.state === "closed" ? node.state : "open";
    paneLifecycleStateById.set(node.node_id, normalizedState);
    if (node.source_tab_id) {
      paneLifecycleStateById.set(node.source_tab_id, normalizedState);
    }
  }
  const openWorkbenchPanes = sortedWorkbenchPanes.filter((pane) => {
    const state =
      paneLifecycleStateById.get(pane.pane_id) ||
      paneLifecycleStateById.get(pane.tab_id) ||
      "open";
    return state === "open";
  });
  const iconWorkbenchPanes = sortedWorkbenchPanes
    .map((pane) => {
      const state =
        paneLifecycleStateById.get(pane.pane_id) ||
        paneLifecycleStateById.get(pane.tab_id) ||
        "open";
      if (state === "open") return null;
      return { pane, state };
    })
    .filter(
      (row): row is { pane: WorkbenchPane; state: "minimized" | "closed" } =>
        Boolean(row)
    );
  const hitTestIcons: HitIcon[] = iconWorkbenchPanes.map(({ pane }) => {
    const screen = worldToScreen({ x: pane.x, y: pane.y }, desktopCamera);
    return {
      id: pane.pane_id,
      x: screen.x,
      y: screen.y,
      w: 188,
      h: 34,
    };
  });
  const paneScreenRectById = new Map<
    string,
    { x: number; y: number; w: number; h: number; zIndex: number }
  >();
  for (const pane of openWorkbenchPanes) {
    const screen = worldToScreen({ x: pane.x, y: pane.y }, desktopCamera);
    paneScreenRectById.set(pane.pane_id, {
      x: screen.x,
      y: screen.y,
      w: pane.w,
      h: pane.h,
      zIndex: pane.z_index,
    });
  }
  const hitTestPanes: HitPane[] = Array.from(paneScreenRectById.entries()).map(
    ([id, rect]) => ({
      id,
      x: rect.x,
      y: rect.y,
      w: rect.w,
      h: rect.h,
      zIndex: rect.zIndex,
    })
  );
  const showBrokenEdges =
    effectiveDeveloperMode && (activeSection === "Workspace" || activeSection === "Timeline");
  const renderableDesktopEdges = desktopEdges
    .filter((edge) => !edge.broken || showBrokenEdges)
    .map((edge) => {
      const fromRect = paneScreenRectById.get(edge.from_node_id);
      const toRect = paneScreenRectById.get(edge.to_node_id);
      if (!fromRect || !toRect) {
        return null;
      }
      const label = (edge.label || edge.source_anchor_text || edge.source_url || "").trim();
      const relativeTime = formatRelativeMinutes(edge.created_at_ms);
      return {
        id: edge.edge_id,
        label,
        timeLabel: relativeTime,
        timeTitle: formatTs(edge.created_at_ms),
        weakened: edge.weakened,
        broken: edge.broken,
        from: { x: fromRect.x + fromRect.w / 2, y: fromRect.y + fromRect.h / 2 },
        to: { x: toRect.x + toRect.w / 2, y: toRect.y + toRect.h / 2 },
      };
    })
    .filter((edge): edge is {
      id: string;
      label: string;
      timeLabel: string;
      timeTitle: string;
      weakened: boolean;
      broken: boolean;
      from: { x: number; y: number };
      to: { x: number; y: number };
    } =>
      Boolean(edge)
    );
  const hitTestEdges: HitEdge[] = renderableDesktopEdges.map((edge) => ({
    id: edge.id,
    from: edge.from,
    to: edge.to,
  }));
  const workspaceQuery = workspaceSearch.trim().toLowerCase();
  const filteredWorkspaces = [...workspaces]
    .filter((workspace) => {
      if (!workspaceQuery) return true;
      return workspace.name.toLowerCase().includes(workspaceQuery);
    })
    .sort((a, b) => b.last_opened_at_ms - a.last_opened_at_ms);
  const focusedPane = openWorkbenchPanes.find((pane) => pane.is_focused) ?? null;
  const activeTabPanes = openWorkbenchPanes.filter((pane) => pane.tab_id === activeTabId);
  const activeTab = workbenchTabs.find((tab) => tab.tab_id === activeTabId) ?? null;
  const activePane = focusedPane ?? activeTabPanes[0] ?? null;
  const activeLiveState = activePane ? liveStates[activePane.pane_id] ?? null : null;
  const liveAttachedToActive = Boolean(activeLiveState?.attached);
  const activePanePreviewMode = activePane
    ? panePreviewModes[activePane.pane_id]
    : undefined;
  const activePaneIsOfflinePreview =
    Boolean(activePanePreviewMode === "offline") && !liveAttachedToActive;
  const pluginCatalog: Record<string, PluginManifestMeta> = {};
  for (const plugin of plugins) {
    if (!plugin?.plugin_id) continue;
    pluginCatalog[plugin.plugin_id] = {
      ...plugin,
      settings: pluginSettingsById[plugin.plugin_id] ?? plugin.settings ?? {}
    };
  }
  const pluginToolbarItems = plugins.flatMap((plugin) =>
    (plugin.toolbar ?? []).map((item) => ({
      pluginId: plugin.plugin_id,
      pluginName: plugin.name,
      item
    }))
  );
  const pluginContextItems = plugins.flatMap((plugin) =>
    (plugin.context_menu ?? []).map((item) => ({
      pluginId: plugin.plugin_id,
      pluginName: plugin.name,
      item
    }))
  );
  const pluginDockCommands: DockCommand[] = plugins.flatMap((plugin) =>
    (plugin.commands ?? []).map((command) => ({
      id: `plugin-command:${plugin.plugin_id}:${command.id}`,
      label: command.label || command.id,
      matchText:
        command.match_text ||
        `${plugin.name} ${command.label || command.id}`.toLowerCase(),
      run: async () => {
        await executePluginMenuAction(plugin.plugin_id, command);
      },
    }))
  );
  const dockCommands: DockCommand[] = [
    {
      id: "new-pane",
      label: "New Pane",
      matchText: "new pane",
      run: async () => {
        await createTabFromPopup("https://www.bing.com/");
      },
    },
    {
      id: "workspace-manager",
      label: "Workspace Manager",
      matchText: "workspace manager",
      run: async () => {
        await createTabFromPopup("app://workspace-manager");
      },
    },
    {
      id: "settings",
      label: "Settings",
      matchText: "settings",
      run: async () => {
        await createTabFromPopup("app://settings");
      },
    },
    {
      id: "link-open-child",
      label: "Link Open Mode: Open Child Pane",
      matchText: "link open mode child",
      run: async () => {
        await updateLinkOpenModeSetting("child");
        setDockNotice("Default link mode updated: Open Child Pane.");
      },
    },
    {
      id: "link-open-here",
      label: "Link Open Mode: Open Here",
      matchText: "link open mode here",
      run: async () => {
        await updateLinkOpenModeSetting("here");
        setDockNotice("Default link mode updated: Open Here.");
      },
    },
    {
      id: "new-pane-in-environment",
      label: "New Pane in Environment...",
      matchText: "new pane in environment",
      run: async () => {
        await createTabFromPopup("app://env/select");
      },
    },
    {
      id: "active-pane-go-online",
      label: "Go Online (Active Pane)",
      matchText: "go online active pane",
      run: async () => {
        if (!activePane) return;
        setPaneAutoLiveDisabled((prev) => ({ ...prev, [activePane.pane_id]: false }));
        await attachLive(activePane);
      },
    },
    {
      id: "active-pane-go-offline",
      label: "Go Offline (Active Pane)",
      matchText: "go offline active pane",
      run: async () => {
        if (!activePane) return;
        await detachLive(activePane.pane_id, {
          skipCache: !isPaneQuickResumeEnabled(activePane),
        });
        setPaneAutoLiveDisabled((prev) => ({ ...prev, [activePane.pane_id]: true }));
        setPanePreviewModes((prev) => ({ ...prev, [activePane.pane_id]: "offline" }));
      },
    },
    {
      id: "active-pane-toggle-quick-resume",
      label: "Toggle Quick Resume (Active Pane)",
      matchText: "toggle quick resume active pane",
      run: async () => {
        if (!activePane) return;
        const enabled = !isPaneQuickResumeEnabled(activePane);
        await setPaneQuickResumeEnabled(activePane, enabled);
        setDockNotice(
          enabled
            ? "Quick Resume enabled for active pane."
            : "Quick Resume disabled for active pane."
        );
      },
    },
    {
      id: "active-pane-snapshot-create",
      label: "Create Pane Snapshot (Active Pane)",
      matchText: "create pane snapshot active pane",
      run: async () => {
        if (!activePane) return;
        await createPaneSnapshot(activePane);
      },
    },
    {
      id: "active-pane-snapshot-restore-latest",
      label: "Restore Latest Pane Snapshot (Active Pane)",
      matchText: "restore latest pane snapshot active pane",
      run: async () => {
        if (!activePane) return;
        await restoreLatestPaneSnapshot(activePane);
      },
    },
    ...pluginDockCommands,
  ];
  const rankedDockCommands = rankDockMatches(dockCommands, dockQuery, dockMru);
  const liveTabIds = new Set(
    Object.values(liveStates)
      .filter((state) => state.attached && state.tab_id)
      .map((state) => state.tab_id as string)
  );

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
  const canvasRef = React.useRef<HTMLDivElement | null>(null);
  const panesRef = React.useRef<WorkbenchPane[]>([]);
  const draggingTabIdRef = React.useRef<string | null>(null);
  const dragStateRef = React.useRef<PaneDragState | null>(null);
  const desktopPanRef = React.useRef<DesktopPanState | null>(null);
  const desktopCameraRef = React.useRef<DesktopCameraState>(desktopCamera);
  const desktopWasdKeysRef = React.useRef<Set<string>>(new Set());
  const desktopWasdRafRef = React.useRef<number | null>(null);
  const desktopWasdLastTsRef = React.useRef<number>(0);
  const paneHeaderEditRef = React.useRef<PaneHeaderEdit>({ kind: "none" });
  const paneHeaderEditInputRef = React.useRef<HTMLInputElement | null>(null);
  const dockInputRef = React.useRef<HTMLInputElement | null>(null);
  const paneHeaderClickTimerRef = React.useRef<number | null>(null);
  const offlineCacheRunRef = React.useRef<number>(0);
  const liveScrollRestoreRef = React.useRef<Record<string, number>>({});
  const liveAttachPendingRef = React.useRef<Set<string>>(new Set());
  const liveBoundsPendingRef = React.useRef<Set<string>>(new Set());
  const liveBoundsRafRef = React.useRef<number | null>(null);
  const liveStatesRef = React.useRef<Record<string, LivePaneState>>({});
  const paneResizeObserverRef = React.useRef<ResizeObserver | null>(null);
  // Guardrails against ghost re-attachment during pane/tab deletion.
  const closingPanesRef = React.useRef<Set<string>>(new Set());
  const closingTabsRef = React.useRef<Set<string>>(new Set());

  // Reduce setBounds spam / overlapping inflight calls.
  const liveBoundsInFlightRef = React.useRef<Set<string>>(new Set());
  const liveBoundsLastSentKeyRef = React.useRef<Record<string, string>>({});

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

  async function loadUiSettings() {
    try {
      const resp = await nativeCall<UiSettingsResponse>("app.getUiSettings");

      const forced = Boolean(resp.dev_ui_forced);
      setDeveloperMode(Boolean(resp.developer_mode) || forced);
      setDeveloperModeForced(forced);
      if (typeof resp.settings_schema_version === "number") {
        setSettingsSchemaVersion(Math.max(0, Math.floor(resp.settings_schema_version)));
      } else {
        setSettingsSchemaVersion(0);
      }
      if (Array.isArray(resp.supported_locales)) {
        const normalized = Array.from(
          new Set(
            resp.supported_locales
              .filter((item): item is string => typeof item === "string")
              .map((item) => normalizeLocale(item))
          )
        );
        setSupportedLocales(normalized.length ? normalized : [...SUPPORTED_LOCALES]);
      } else {
        setSupportedLocales([...SUPPORTED_LOCALES]);
      }
      setUiLocale(normalizeLocale(resp.locale));
      setLocaleRestartNeeded(false);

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
      if (typeof resp.search_engine_url_template === "string" && resp.search_engine_url_template.trim()) {
        setSearchEngineUrlTemplate(resp.search_engine_url_template);
      } else {
        setSearchEngineUrlTemplate(DEFAULT_SEARCH_ENGINE_URL_TEMPLATE);
      }
      if (typeof resp.max_query_chars === "number") {
        const nextCap = Math.max(64, Math.min(4096, Math.floor(resp.max_query_chars)));
        setMaxQueryChars(nextCap);
      } else {
        setMaxQueryChars(DEFAULT_MAX_QUERY_CHARS);
      }
      if (resp.link_open_mode === "here" || resp.link_open_mode === "child") {
        setLinkOpenMode(resp.link_open_mode);
      } else {
        setLinkOpenMode("child");
      }
      if (Array.isArray(resp.dock_mru)) {
        setDockMru(
          resp.dock_mru.filter((item): item is string => typeof item === "string")
        );
      } else {
        setDockMru([]);
      }

      // ---- Graphics / rendering ----
      if (isRenderBackend(resp.render_backend)) {
        setRenderBackend(resp.render_backend);
      }
      if (typeof resp.render_auto_fallback === "boolean") {
        setRenderAutoFallback(resp.render_auto_fallback);
      }
      if (typeof resp.render_effective === "string") {
        setRenderEffective(resp.render_effective);
      }
      if (typeof resp.render_recommended === "string") {
        setRenderRecommended(resp.render_recommended);
      }
      if (typeof resp.render_dx12_available === "boolean") {
        setRenderDx12Available(resp.render_dx12_available);
      } else {
        setRenderDx12Available(null);
      }
      if (typeof resp.render_fallback_applied === "boolean") {
        setRenderFallbackApplied(resp.render_fallback_applied);
      } else {
        setRenderFallbackApplied(false);
      }
      if (typeof resp.render_fallback_reason === "string") {
        setRenderFallbackReason(resp.render_fallback_reason);
      } else {
        setRenderFallbackReason("");
      }

      if (resp.storage_governance && typeof resp.storage_governance === "object") {
        setStorageGovernance(resp.storage_governance);
        if (typeof resp.storage_governance.global_limit_bytes === "number") {
          setStorageGlobalLimitMbDraft(
            String(Math.max(1, Math.floor(resp.storage_governance.global_limit_bytes / (1024 * 1024))))
          );
        }
        if (typeof resp.storage_governance.gc_interval_hours === "number") {
          setStorageGcIntervalHoursDraft(String(resp.storage_governance.gc_interval_hours));
        }
      } else {
        setStorageGovernance(null);
      }
      if (resp.storage_usage && typeof resp.storage_usage === "object") {
        setStorageUsage(resp.storage_usage);
      } else {
        setStorageUsage(null);
      }

      // loaded from native => not “pending restart”
      setRenderRestartNeeded(false);
    } catch {
      setDeveloperMode(false);
      setDeveloperModeForced(false);
      setSettingsSchemaVersion(0);
      setUiLocale(DEFAULT_LOCALE);
      setSupportedLocales([...SUPPORTED_LOCALES]);
      setLocaleRestartNeeded(false);
      setSearchEngineUrlTemplate(DEFAULT_SEARCH_ENGINE_URL_TEMPLATE);
      setMaxQueryChars(DEFAULT_MAX_QUERY_CHARS);
      setLinkOpenMode("child");
      setDockMru([]);
      setStorageGovernance(null);
      setStorageUsage(null);
      setStorageCandidates([]);
      setStorageOverQuota(false);
      setStorageError("");
    }
  }

  async function loadPluginRegistry() {
    try {
      const resp = await nativeCall<PluginListResponse>("plugin.list");
      const rows = Array.isArray(resp.plugins) ? resp.plugins : [];
      setPlugins(rows);
      const nextSettings: Record<string, Record<string, any>> = {};
      for (const plugin of rows) {
        if (!plugin?.plugin_id) continue;
        const values =
          plugin.settings && typeof plugin.settings === "object" ? plugin.settings : {};
        nextSettings[plugin.plugin_id] = values;
      }
      setPluginSettingsById(nextSettings);
      setPluginWarning(typeof resp.warning === "string" ? resp.warning : "");
    } catch (e) {
      setPlugins([]);
      setPluginSettingsById({});
      setPluginWarning((e as Error).message);
    }
  }

  async function updatePluginSetting(pluginId: string, key: string, value: any) {
    const prev = pluginSettingsById[pluginId] ?? {};
    setPluginSettingsById((current) => ({
      ...current,
      [pluginId]: {
        ...prev,
        [key]: value
      }
    }));
    try {
      const resp = await nativeCall<PluginSettingsResponse>("plugin.setSettings", {
        plugin_id: pluginId,
        values: {
          [key]: value
        }
      });
      if (resp.values && typeof resp.values === "object") {
        setPluginSettingsById((current) => ({
          ...current,
          [pluginId]: resp.values ?? {}
        }));
      }
      setPluginWarning("");
    } catch (e) {
      setPluginSettingsById((current) => ({
        ...current,
        [pluginId]: prev
      }));
      setPluginWarning((e as Error).message);
    }
  }

  async function executePluginMenuAction(
    pluginId: string,
    item: { action?: string; target_url?: string; label?: string },
    pane?: WorkbenchPane
  ) {
    const action = item.action ?? "open_plugin_pane";
    if (action !== "open_plugin_pane") {
      setDockNotice(`Unsupported plugin action: ${action}`);
      return;
    }
    let targetUrl = (item.target_url ?? "").trim();
    if (!targetUrl) {
      targetUrl = buildPluginPaneUrl(pluginId, "home");
    }
    if (pane) {
      targetUrl = targetUrl.replaceAll("{pane_id}", encodeURIComponent(pane.pane_id));
      targetUrl = targetUrl.replaceAll("{tab_id}", encodeURIComponent(pane.tab_id));
    }
    await createTabFromPopup(targetUrl);
  }

  useEffect(() => {
    void loadUiSettings();
    void refreshStorageGovernance();
    void loadPluginRegistry();
  }, []);

  useEffect(() => {
    if (activeSection === "Settings" && settingsSection === "Privacy") {
      void refreshStorageGovernance();
    }
    if (activeSection === "Settings" && settingsSection === "Plugins") {
      void loadPluginRegistry();
    }
  }, [activeSection, settingsSection]);

  useEffect(() => {
    void loadWorkbenchState();
  }, []);

  useEffect(() => {
    if (!activeWorkspaceId) return;
    void loadDesktopGraphState(activeWorkspaceId);
  }, [activeWorkspaceId]);

  useEffect(() => {
    const handleExitCache = (event: CustomEvent) => {
      const detail = event?.detail as { tab_id?: string; pane_id?: string } | undefined;
      const paneId = typeof detail?.pane_id === "string" ? detail?.pane_id : "";
      const tabId = typeof detail?.tab_id === "string" ? detail?.tab_id : "";
      const liveTab = tabId
        ? workbenchTabs.find((row) => row.tab_id === tabId)
        : null;
      (async () => {
        try {
          if (paneId && liveTab) {
            await startOfflineCache(liveTab, "app_exit", { paneId });
          }
        } finally {
          await nativeCall("app.requestExit", {});
        }
      })();
    };
    window.addEventListener("app-exit-cache", handleExitCache as EventListener);
    return () => {
      window.removeEventListener("app-exit-cache", handleExitCache as EventListener);
    };
  }, [workbenchTabs]);

  // Handle popup interception from native (target=_blank, window.open, etc.)
  useEffect(() => {
    const handlePopupOpenUrl = async (event: Event) => {
      const customEvent = event as CustomEvent<{
        url?: string;
        opener_pane_id?: string;
        disposition?: string;
        user_gesture?: boolean;
      }>;
      const { url, opener_pane_id } = customEvent.detail || {};
      if (!url || typeof url !== "string" || !url.trim()) return;
      console.debug("ui:popup-open-url", customEvent.detail);
      if (linkOpenMode === "here" && opener_pane_id) {
        await openPopupInCurrentPane(url.trim(), opener_pane_id);
        return;
      }
      // Default mode: create a child pane for popup URLs.
      const openerPane =
        panesRef.current.find((pane) => pane.pane_id === opener_pane_id) ??
        workbenchPanes.find((pane) => pane.pane_id === opener_pane_id) ??
        null;
      const created = await createTabFromPopup(url.trim(), opener_pane_id);
      if (created && openerPane) {
        await createDesktopReferenceEdge(openerPane, created.pane, url.trim(), "");
      }
    };
    window.addEventListener("popup-open-url", handlePopupOpenUrl);
    return () => {
      window.removeEventListener("popup-open-url", handlePopupOpenUrl);
    };
  }, [activeWorkspaceId, workbenchPanes, workbenchTabs, linkOpenMode]);

  useEffect(() => {
    const handleLinkClickOpenUrl = async (event: Event) => {
      const customEvent = event as CustomEvent<{
        url?: string;
        opener_pane_id?: string;
        anchor_text?: string;
        source?: string;
      }>;
      const detail = customEvent.detail || {};
      const targetUrl = typeof detail.url === "string" ? detail.url.trim() : "";
      if (!targetUrl) return;
      const openerPaneId =
        typeof detail.opener_pane_id === "string" ? detail.opener_pane_id : "";
      const anchorText =
        typeof detail.anchor_text === "string" ? detail.anchor_text.trim() : "";

      if (linkOpenMode === "here" && openerPaneId) {
        await openPopupInCurrentPane(targetUrl, openerPaneId);
        return;
      }

      const openerPane =
        panesRef.current.find((pane) => pane.pane_id === openerPaneId) ??
        workbenchPanes.find((pane) => pane.pane_id === openerPaneId) ??
        null;
      const created = await createTabFromPopup(targetUrl, openerPaneId || undefined);
      if (created && openerPane) {
        await createDesktopReferenceEdge(
          openerPane,
          created.pane,
          targetUrl,
          anchorText
        );
      }
    };
    window.addEventListener("link-click-open-url", handleLinkClickOpenUrl);
    return () => {
      window.removeEventListener("link-click-open-url", handleLinkClickOpenUrl);
    };
  }, [linkOpenMode, workbenchPanes, workbenchTabs, desktopNodes, desktopEdges]);

  useEffect(() => {
    if (!paneIconMenu) return;
    const handleDown = () => setPaneIconMenu(null);
    window.addEventListener("mousedown", handleDown);
    return () => {
      window.removeEventListener("mousedown", handleDown);
    };
  }, [paneIconMenu]);

  useEffect(() => {
    const drainQueue = () => {
      const queue = (window as any).__externalOpenUrlQueue;
      if (!Array.isArray(queue) || queue.length === 0) return;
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
    window.addEventListener("external-open-url", handleExternalOpenUrl as EventListener);
    return () => {
      window.removeEventListener("external-open-url", handleExternalOpenUrl as EventListener);
    };
  }, [activeTabId, activeWorkspaceId, workbenchPanes, workspaces.length]);

  useEffect(() => {
    let alive = true;
    const tick = async () => {
      if (!alive) return;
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
    const reconcile = async () => {
      for (const tab of workbenchTabs) {
        if (!tab.tab_id || !tab.url_last) continue;
        await reconcileEdgeDriftForTab(tab.tab_id, tab.url_last);
      }
    };
    void reconcile();
  }, [workbenchTabs, desktopEdges, desktopNodes]);

  useEffect(() => {
    desktopCameraRef.current = desktopCamera;
  }, [desktopCamera]);

  useEffect(() => {
    queueAllLiveBoundsSync();
  }, [desktopCamera]);

  useEffect(() => {
    const previous = liveStatesRef.current;
    liveStatesRef.current = liveStates;
    for (const [paneId, state] of Object.entries(liveStates)) {
      if (state?.attached && !previous[paneId]?.attached) {
        queueLiveBoundsSync(paneId);
      }
    }
  }, [liveStates]);

  useEffect(() => {
    paneHeaderEditRef.current = paneHeaderEdit;
  }, [paneHeaderEdit]);

  useEffect(() => {
    if (paneHeaderEdit.kind === "none") return;
    const input = paneHeaderEditInputRef.current;
    if (input) {
      input.focus();
      input.select();
    }
  }, [paneHeaderEdit]);

  useEffect(() => {
    if (!dockOpen) return;
    const id = window.setTimeout(() => {
      dockInputRef.current?.focus();
      dockInputRef.current?.select();
    }, 0);
    return () => window.clearTimeout(id);
  }, [dockOpen]);

  useEffect(() => {
    if (!rankedDockCommands.length) {
      setDockActiveIndex(0);
      return;
    }
    setDockActiveIndex((prev) => {
      if (prev < 0) return 0;
      if (prev >= rankedDockCommands.length) return rankedDockCommands.length - 1;
      return prev;
    });
  }, [rankedDockCommands.length, dockQuery]);

  useEffect(() => {
    const handleDockHotkey = (event: KeyboardEvent) => {
      const key = event.key.toLowerCase();
      if ((event.ctrlKey || event.metaKey) && key === "k") {
        event.preventDefault();
        setDockOpen((prev) => !prev);
        setDockNotice("");
        return;
      }
      if (!dockOpen) return;
      if (event.key === "Escape") {
        event.preventDefault();
        setDockOpen(false);
        return;
      }
      if (event.key === "ArrowDown") {
        event.preventDefault();
        if (!rankedDockCommands.length) return;
        setDockActiveIndex((prev) =>
          Math.min(rankedDockCommands.length - 1, prev + 1)
        );
        return;
      }
      if (event.key === "ArrowUp") {
        event.preventDefault();
        setDockActiveIndex((prev) => Math.max(0, prev - 1));
      }
    };
    window.addEventListener("keydown", handleDockHotkey);
    return () => window.removeEventListener("keydown", handleDockHotkey);
  }, [dockOpen, rankedDockCommands.length]);

  useEffect(() => {
    tabTitleEditRef.current = tabTitleEdit;
  }, [tabTitleEdit]);

  useEffect(() => {
    if (!tabTitleEdit?.tab_id) return;
    const input = tabTitleEditInputRef.current;
    if (input) {
      input.focus();
      input.select();
    }
  }, [tabTitleEdit?.tab_id]);

  useEffect(() => {
    if (!desktopNodes.length || !workbenchPanes.length) return;
    const quickResumePaneIds = new Set<string>();
    for (const pane of workbenchPanes) {
      const node = findDesktopNodeForPane(pane);
      if (node?.quick_resume_enabled) {
        quickResumePaneIds.add(pane.pane_id);
      }
    }
    if (!quickResumePaneIds.size) return;
    setPanePreviewModes((prev) => {
      const next = { ...prev };
      let changed = false;
      for (const paneId of quickResumePaneIds) {
        if (next[paneId] !== "offline") {
          next[paneId] = "offline";
          changed = true;
        }
      }
      return changed ? next : prev;
    });
  }, [desktopNodes, workbenchPanes]);

  useEffect(() => {
    if (!activeWorkspaceId) return;
    for (const pane of openWorkbenchPanes) {
      if (panePreviewModes[pane.pane_id] === "offline") continue;
      if (paneAutoLiveDisabled[pane.pane_id]) continue;

      // prevent attach during pane/tab closing
      if (closingPanesRef.current.has(pane.pane_id)) continue;
      if (pane.tab_id && closingTabsRef.current.has(pane.tab_id)) continue;

      // prevent attach if tab doesn't exist (avoid window where tab is deleted but pane is not yet removed from array)
      const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
      if (!tab) continue;

      const route = parseNavigablePaneRoute(tab.url_last || "");
      if (!isWebPaneRoute(route)) {
        if (liveStatesRef.current[pane.pane_id]?.attached) {
          void detachLive(pane.pane_id, { skipCache: true });
        }
        continue;
      }

      void ensureLiveForPane(pane, { url: route.normalized });
    }
  }, [
    activeWorkspaceId,
    openWorkbenchPanes,
    workbenchTabs,
    panePreviewModes,
    liveStates,
    paneAutoLiveDisabled,
  ]);

  useEffect(() => {
    setPanePreviewModes((prev) => {
      const next: Record<string, PanePreviewMode> = {};
      const ids = new Set(workbenchPanes.map((pane) => pane.pane_id));
      let changed = false;
      for (const [key, value] of Object.entries(prev)) {
        if (ids.has(key)) {
          next[key] = value;
        } else {
          changed = true;
        }
      }
      return changed ? next : prev;
    });
    setMaximizedPanes((prev) => {
      const next: Record<string, { x: number; y: number; w: number; h: number }> =
        {};
      const ids = new Set(workbenchPanes.map((pane) => pane.pane_id));
      let changed = false;
      for (const [key, value] of Object.entries(prev)) {
        if (ids.has(key)) {
          next[key] = value;
        } else {
          changed = true;
        }
      }
      return changed ? next : prev;
    });
  }, [workbenchPanes]);

  useEffect(() => {
    for (const pane of workbenchPanes) {
      if (liveStatesRef.current[pane.pane_id]?.attached) {
        queueLiveBoundsSync(pane.pane_id);
      }
    }
  }, [workbenchPanes]);

  useEffect(() => {
    if (typeof ResizeObserver === "undefined") return;
    if (!paneResizeObserverRef.current) {
      paneResizeObserverRef.current = new ResizeObserver((entries) => {
        for (const entry of entries) {
          const target = entry.target as HTMLElement;
          const paneId = target.dataset.paneId;
          if (paneId) {
            queueLiveBoundsSync(paneId);
          }
        }
      });
    }
    const observer = paneResizeObserverRef.current;
    const observed: HTMLElement[] = [];
    for (const [paneId, state] of Object.entries(liveStates)) {
      if (!state?.attached) continue;
      const element = document.querySelector(
        `[data-pane-id="${paneId}"]`
      ) as HTMLElement | null;
      if (element) {
        observer.observe(element);
        observed.push(element);
      }
    }
    return () => {
      for (const element of observed) {
        observer.unobserve(element);
      }
    };
  }, [liveStates, workbenchPanes]);

  useEffect(() => {
    const handleViewportChange = () => {
      queueAllLiveBoundsSync();
    };
    window.addEventListener("scroll", handleViewportChange, true);
    window.visualViewport?.addEventListener("resize", handleViewportChange);
    window.visualViewport?.addEventListener("scroll", handleViewportChange);
    return () => {
      window.removeEventListener("scroll", handleViewportChange, true);
      window.visualViewport?.removeEventListener("resize", handleViewportChange);
      window.visualViewport?.removeEventListener("scroll", handleViewportChange);
    };
  }, []);

  useEffect(() => {
    const handleResize = () => {
      if (canvasRef.current && Object.keys(maximizedPanes).length) {
        const bounds = canvasRef.current.getBoundingClientRect();
        const nextW = Math.max(1, bounds.width);
        const nextH = Math.max(1, bounds.height);
        setWorkbenchPanes((prev) => {
          let changed = false;
          const next = prev.map((pane) => {
            if (!maximizedPanes[pane.pane_id]) return pane;
            changed = true;
            return {
              ...pane,
              x: desktopCameraRef.current.x,
              y: desktopCameraRef.current.y,
              w: nextW,
              h: nextH,
            };
          });
          return changed ? next : prev;
        });
      }
      queueAllLiveBoundsSync();
    };
    window.addEventListener("resize", handleResize);
    return () => {
      window.removeEventListener("resize", handleResize);
    };
  }, [maximizedPanes]);

  useEffect(() => {
    const handleMove = (event: MouseEvent) => {
      const pan = desktopPanRef.current;
      if (pan) {
        const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
        const dx = (event.clientX - pan.startMouseX) / zoom;
        const dy = (event.clientY - pan.startMouseY) / zoom;
        setDesktopCamera((prev) => ({
          ...prev,
          x: pan.startCameraX - dx,
          y: pan.startCameraY - dy,
        }));
        return;
      }

      const drag = dragStateRef.current;
      if (!drag) return;
      const pane = panesRef.current.find((item) => item.pane_id === drag.pane_id);
      if (!pane) return;
      const bounds = canvasRef.current?.getBoundingClientRect();
      const dx = event.clientX - drag.startMouseX;
      const dy = event.clientY - drag.startMouseY;
      const minW = 160;
      const minH = 120;
      if (drag.mode === "move") {
        const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
        let nextX = drag.startX + dx / zoom;
        let nextY = drag.startY + dy / zoom;
        if (bounds) {
          const camera = desktopCameraRef.current;
          const maxX = camera.x + Math.max(0, (bounds.width - drag.startW) / zoom);
          const maxY = camera.y + Math.max(0, (bounds.height - drag.startH) / zoom);
          nextX = Math.max(camera.x, Math.min(nextX, maxX));
          nextY = Math.max(camera.y, Math.min(nextY, maxY));
        }
        drag.lastX = nextX;
        drag.lastY = nextY;
        setWorkbenchPanes((prev) =>
          prev.map((item) =>
            item.pane_id === drag.pane_id ? { ...item, x: nextX, y: nextY } : item
          )
        );
      } else {
        let nextW = drag.startW + dx;
        let nextH = drag.startH + dy;
        if (bounds) {
          const camera = desktopCameraRef.current;
          const screenPos = worldToScreen({ x: drag.startX, y: drag.startY }, camera);
          nextW = Math.min(nextW, bounds.width - screenPos.x);
          nextH = Math.min(nextH, bounds.height - screenPos.y);
        }
        nextW = Math.max(minW, nextW);
        nextH = Math.max(minH, nextH);
        drag.lastW = nextW;
        drag.lastH = nextH;
        setWorkbenchPanes((prev) =>
          prev.map((item) =>
            item.pane_id === drag.pane_id ? { ...item, w: nextW, h: nextH } : item
          )
        );
      }
      queueLiveBoundsSync(drag.pane_id);
    };

    const handleUp = () => {
      if (desktopPanRef.current) {
        desktopPanRef.current = null;
        setDesktopPanActive(false);
        document.body.style.cursor = "";
      }

      const drag = dragStateRef.current;
      if (!drag) return;
      dragStateRef.current = null;
      document.body.style.userSelect = "";
      const pane = panesRef.current.find((item) => item.pane_id === drag.pane_id);
      if (pane) {
        const nextPane = {
          ...pane,
          x: drag.lastX,
          y: drag.lastY,
          w: drag.lastW,
          h: drag.lastH
        };
        void persistPaneLayout(nextPane);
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
    const keyToAxis: Record<string, { x: number; y: number }> = {
      w: { x: 0, y: -1 },
      a: { x: -1, y: 0 },
      s: { x: 0, y: 1 },
      d: { x: 1, y: 0 },
    };

    const shouldIgnore = (event: KeyboardEvent) => {
      if (event.repeat) return true;
      const target = event.target as HTMLElement | null;
      if (!target) return false;
      const tag = target.tagName.toLowerCase();
      if (target.isContentEditable) return true;
      if (tag === "input" || tag === "textarea" || tag === "select") return true;
      return false;
    };

    const tick = (ts: number) => {
      if (!desktopWasdKeysRef.current.size) {
        desktopWasdRafRef.current = null;
        desktopWasdLastTsRef.current = 0;
        return;
      }
      const lastTs = desktopWasdLastTsRef.current || ts;
      const dt = Math.max(0, Math.min(0.05, (ts - lastTs) / 1000));
      desktopWasdLastTsRef.current = ts;

      const speedWorldPerSec = 900;
      let axisX = 0;
      let axisY = 0;
      for (const key of desktopWasdKeysRef.current) {
        const axis = keyToAxis[key];
        if (!axis) continue;
        axisX += axis.x;
        axisY += axis.y;
      }
      if (axisX !== 0 || axisY !== 0) {
        const len = Math.hypot(axisX, axisY) || 1;
        const moveX = (axisX / len) * speedWorldPerSec * dt;
        const moveY = (axisY / len) * speedWorldPerSec * dt;
        setDesktopCamera((prev) => panDesktopCamera(prev, moveX, moveY));
      }

      desktopWasdRafRef.current = window.requestAnimationFrame(tick);
    };

    const ensureRaf = () => {
      if (desktopWasdRafRef.current !== null) return;
      desktopWasdRafRef.current = window.requestAnimationFrame(tick);
    };

    const onKeyDown = (event: KeyboardEvent) => {
      const key = event.key.toLowerCase();
      if (!(key in keyToAxis)) return;
      if (shouldIgnore(event)) return;
      desktopWasdKeysRef.current.add(key);
      ensureRaf();
      event.preventDefault();
    };

    const onKeyUp = (event: KeyboardEvent) => {
      const key = event.key.toLowerCase();
      if (!(key in keyToAxis)) return;
      desktopWasdKeysRef.current.delete(key);
    };

    window.addEventListener("keydown", onKeyDown);
    window.addEventListener("keyup", onKeyUp);
    return () => {
      window.removeEventListener("keydown", onKeyDown);
      window.removeEventListener("keyup", onKeyUp);
      desktopWasdKeysRef.current.clear();
      if (desktopWasdRafRef.current !== null) {
        window.cancelAnimationFrame(desktopWasdRafRef.current);
      }
      desktopWasdRafRef.current = null;
      desktopWasdLastTsRef.current = 0;
    };
  }, []);

  useEffect(() => {
    for (const state of Object.values(liveStates)) {
      if (!state.attached || !state.tab_id) continue;
      const tab = workbenchTabs.find((row) => row.tab_id === state.tab_id);
      if (!tab) continue;
      if (state.url && tab.url_last !== state.url) {
        void updateTabUrl(state.tab_id, state.url);
      }
      if (state.title && tab.title_last !== state.title) {
        void updateTabTitle(state.tab_id, state.title);
      }
    }
  }, [liveStates, workbenchTabs]);

  useEffect(() => {
    const liveByTab: Record<string, { loading: boolean }> = {};
    for (const state of Object.values(liveStates)) {
      if (!state.attached || !state.tab_id) continue;
      const key = state.tab_id;
      const existing = liveByTab[key];
      if (existing) {
        existing.loading = existing.loading || state.loading;
      } else {
        liveByTab[key] = { loading: state.loading };
      }
    }

    for (const tab of workbenchTabs) {
      const live = liveByTab[tab.tab_id];
      if (live) {
        const nextState = live.loading ? "live_loading" : "live_ready";
        if (tab.resume_state !== nextState) {
          void updateTabResumeState(tab.tab_id, nextState);
        }
        continue;
      }
      if (tab.resume_state && tab.resume_state.startsWith("live_")) {
        const artifacts = getOfflineArtifacts(tab);
        let nextState = "unloaded";
        if (hasOfflineMhtml(tab)) {
          nextState = "offline_ready";
        } else if (artifacts) {
          nextState = "offline_unavailable";
        }
        if (tab.resume_state !== nextState) {
          void updateTabResumeState(tab.tab_id, nextState);
        }
      }
    }
  }, [liveStates, workbenchTabs]);

  useEffect(() => {
    for (const state of Object.values(liveStates)) {
      if (!state.attached || state.loading || !state.tab_id || !state.pane_id) {
        continue;
      }
      const tab = workbenchTabs.find((row) => row.tab_id === state.tab_id);
      if (!tab || !tab.last_scroll || typeof tab.last_scroll !== "object") continue;
      const scrollY =
        typeof tab.last_scroll.y === "number" ? tab.last_scroll.y : null;
      const scrollRatio =
        typeof tab.last_scroll.ratio === "number" ? tab.last_scroll.ratio : null;
      if (scrollY === null && scrollRatio === null) continue;
      const gen = state.attach_generation;
      if (liveScrollRestoreRef.current[state.pane_id] === gen) continue;
      liveScrollRestoreRef.current[state.pane_id] = gen;
      const params: Record<string, any> = { pane_id: state.pane_id, timeout_ms: 3000 };
      if (scrollY !== null) {
        params.scroll_y = scrollY;
      } else if (scrollRatio !== null) {
        params.scroll_ratio = scrollRatio;
      }
      void callLive("live.restoreScroll", params, { timeoutMs: 3500, silent: true });
    }
  }, [liveStates, workbenchTabs]);

  useEffect(() => {
    const defaults = { workbench: true, tabs: true, timeline: true, templates: true };
    const prefs = activeWorkspace?.ui_prefs;
    if (
      prefs &&
      typeof prefs === "object" &&
      prefs.sidebar_sections &&
      typeof prefs.sidebar_sections === "object"
    ) {
      setSidebarSectionsOpen({ ...defaults, ...prefs.sidebar_sections });
    } else {
      setSidebarSectionsOpen(defaults);
    }
  }, [activeWorkspaceId, activeWorkspace?.ui_prefs]);

  useEffect(() => {
    if (activeSection !== "Settings") return;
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
  }, [activeSection, settingsSection, logFilter, effectiveDeveloperMode]);

  useEffect(() => {
    if (activeSection !== "Settings") return;
    if (settingsSection !== "About") return;
    void refreshBuildInfo();
  }, [activeSection, settingsSection]);

  useEffect(() => {
    if (activeSection !== "Templates") return;
    void refreshTemplates();
  }, [activeSection]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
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
  }, [activeSection, workspaceSchemaId]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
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
  }, [activeSection, workspaceSchemaId, workspaceSchemas, workspaceViewId]);

  useEffect(() => {
    if (activeSection !== "Workbench" && activeSection !== "Timeline") return;
    void refreshSnapshots();
  }, [activeSection]);

  useEffect(() => {
    if (activeSection !== "Workbench" && activeSection !== "Workspace") return;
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
  }, [activeSection]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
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
  }, [activeSection, workspaceSchemaId, selectedPageId, workspaceRows]);

  useEffect(() => {
    setSystemBlockExpanded({});
    setSystemBlockDetails({});
  }, [selectedPageId]);

  useEffect(() => {
    if (activeSection !== "Workspace") return;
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

  function normalizeLiveState(state?: LivePaneState | null): LivePaneState {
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

  function normalizeLiveStates(states?: LivePaneState[] | null) {
    const next: Record<string, LivePaneState> = {};
    if (!states) return next;
    for (const entry of states) {
      const normalized = normalizeLiveState(entry);
      if (!normalized.pane_id) continue;
      next[normalized.pane_id] = normalized;
    }
    return next;
  }

  function getOfflineArtifacts(tab?: WorkbenchTab | null) {
    if (!tab || !tab.offline_artifacts || typeof tab.offline_artifacts !== "object") {
      return null;
    }
    return tab.offline_artifacts as Record<string, any>;
  }

  function hasOfflineMhtml(tab?: WorkbenchTab | null) {
    const artifacts = getOfflineArtifacts(tab);
    return Boolean(artifacts && typeof artifacts.mhtml_relpath === "string");
  }

  function getEffectiveResumeState(tab?: WorkbenchTab | null) {
    if (!tab) return "unloaded";
    const state = tab.resume_state || "unloaded";
    if (state.startsWith("live_")) {
      if (!liveTabIds.has(tab.tab_id)) {
        return hasOfflineMhtml(tab) ? "offline_ready" : "unloaded";
      }
    }
    return state;
  }

  function offlineAssetUrl(workspaceId: string, relpath: string) {
    const trimmed = relpath.replace(/^\/+/, "");
    return `app://offline/${workspaceId}/${trimmed}`;
  }

  function offlinePreviewUrl(workspaceId: string, tab: WorkbenchTab) {
    const scroll = tab.last_scroll && typeof tab.last_scroll === "object" ? tab.last_scroll : null;
    const scrollY = typeof scroll?.y === "number" ? scroll.y : null;
    const scrollRatio = typeof scroll?.ratio === "number" ? scroll.ratio : null;
    const params: string[] = [];
    if (scrollY !== null) {
      params.push(`y=${scrollY}`);
    } else if (scrollRatio !== null) {
      params.push(`ratio=${scrollRatio}`);
    }
    const qs = params.length ? `?${params.join("&")}` : "";
    return `app://offline/${workspaceId}/preview/${tab.tab_id}${qs}`;
  }

  function offlineUnavailableReason(tab?: WorkbenchTab | null) {
    const artifacts = getOfflineArtifacts(tab);
    if (!artifacts) return "";
    const code =
      typeof artifacts.last_error_code === "string" ? artifacts.last_error_code : "";
    const message =
      typeof artifacts.last_error_message === "string" ? artifacts.last_error_message : "";
    if (code && message) return `${code}: ${message}`;
    return code || message;
  }

  async function loadDesktopGraphState(workspaceId: string) {
    if (!workspaceId) {
      setDesktopNodes([]);
      setDesktopEdges([]);
      return;
    }
    try {
      const resp = await nativeCall<VNextStateResponse>("vnext.getState", {
        workspace_id: workspaceId,
      });
      if (!resp.ok) {
        setDesktopNodes([]);
        setDesktopEdges([]);
        return;
      }
      const nodes = (resp.nodes ?? []).filter(
        (node) => node.workspace_id === workspaceId
      );
      const edges = (resp.edges ?? []).filter(
        (edge) => edge.workspace_id === workspaceId
      );
      const disabled: Record<string, boolean> = {};
      for (const node of nodes) {
        if (node.node_type !== "pane") continue;
        if (node.state === "closed" || node.quick_resume_enabled) {
          disabled[node.node_id] = true;
          if (node.source_tab_id) {
            disabled[node.source_tab_id] = true;
          }
        }
      }
      setDesktopNodes(nodes);
      setDesktopEdges(edges);
      setPaneAutoLiveDisabled(disabled);
    } catch {
      // vnext graph is optional during dual-stack window; keep UI usable.
      setDesktopNodes([]);
      setDesktopEdges([]);
      setPaneAutoLiveDisabled({});
    }
  }

  async function loadWorkbenchState() {
    setWorkbenchLoading(true);
    setWorkbenchError("");
    try {
      const resp = await nativeCall<WorkbenchStateResponse>("state.getWorkbenchState");
      if (!resp.ok) throw new Error("Failed to load workbench state.");
      const nextWorkspaceId = resp.active_workspace_id ?? "";
      setWorkspaces(resp.workspaces ?? []);
      setActiveWorkspaceId(nextWorkspaceId);
      setWorkbenchTabs(resp.tabs ?? []);
      setWorkbenchPanes(resp.panes ?? []);
      setActiveTabId(resp.active_tab_id ?? "");
      setLiveStates(normalizeLiveStates(resp.live ?? null));
      await loadDesktopGraphState(nextWorkspaceId);
      await loadEnvState();
    } catch (e) {
      setWorkbenchError((e as Error).message);
    } finally {
      setWorkbenchLoading(false);
    }
  }

  async function loadEnvState() {
    try {
      const resp = await nativeCall<EnvStateResponse>("env.list");
      if (!resp.ok) return;
      const envs = resp.environments ?? [];
      const bindings = resp.pane_env_bindings ?? [];
      const map: Record<string, string> = {};
      for (const row of bindings) {
        if (row.pane_id && row.env_id) {
          map[row.pane_id] = row.env_id;
        }
      }
      setEnvironments(envs);
      setPaneEnvBindings(map);
      const fallbackDefault =
        envs.find((env) => env.is_default)?.env_id || envs[0]?.env_id || "env_default";
      setDefaultEnvId(resp.default_env_id || fallbackDefault);
    } catch {
      // env.list may be unavailable before migration lands.
    }
  }

  function effectiveDefaultEnvId() {
    return (
      defaultEnvId ||
      environments.find((env) => env.is_default)?.env_id ||
      environments[0]?.env_id ||
      "env_default"
    );
  }

  async function bindPaneToEnvironment(paneId: string, envId: string) {
    if (!paneId || !envId) return;
    try {
      const resp = await nativeCall<{ ok: boolean; binding?: PaneEnvironmentBinding }>(
        "env.bindPane",
        { pane_id: paneId, env_id: envId }
      );
      if (resp?.ok && resp.binding) {
        setPaneEnvBindings((prev) => ({ ...prev, [resp.binding!.pane_id]: resp.binding!.env_id }));
      } else {
        setPaneEnvBindings((prev) => ({ ...prev, [paneId]: envId }));
      }
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function createEnvironment(name: string) {
    try {
      await nativeCall("env.create", { name: name.trim() || "Environment", set_default: false });
      await loadEnvState();
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function setDefaultEnvironment(envId: string) {
    try {
      await nativeCall("env.setDefault", { env_id: envId });
      await loadEnvState();
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function openUrlInEnvironment(envId: string, targetUrl: string) {
    const created = await createTabFromPopup(targetUrl || DEFAULT_NEW_TAB_URL);
    if (created) {
      await bindPaneToEnvironment(created.pane.pane_id, envId);
      await attachLive(created.pane, { url: created.tab.url_last, silent: true });
      await refreshLiveState({ silent: true });
    }
  }

  function withTimeout<T>(promise: Promise<T>, timeoutMs: number, label: string): Promise<T> {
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

  async function callLive<T>(
    method: string,
    params?: any,
    opts?: { timeoutMs?: number; silent?: boolean }
  ): Promise<T | null> {
    const timeoutMs = opts?.timeoutMs ?? 5000;
    try {
      const resp = await withTimeout(nativeCall<T>(method, params), timeoutMs, method);
      if (!opts?.silent) {
        setLiveError("");
      }
      return resp;
    } catch (e) {
      if (!opts?.silent) {
        setLiveError(`${method} failed: ${(e as Error).message}`);
      }
      return null;
    }
  }

  async function callLiveForPane<T>(
    paneId: string,
    method: string,
    params?: any,
    opts?: { timeoutMs?: number; silent?: boolean }
  ): Promise<T | null> {
    return callLive<T>(method, { pane_id: paneId, ...(params ?? {}) }, opts);
  }

  async function refreshLiveState(opts?: { silent?: boolean }) {
    const resp = await callLive<LiveStateResponse>("live.getState", {}, {
      timeoutMs: 2000,
      silent: opts?.silent ?? false
    });
    if (!resp) {
      if (!opts?.silent) {
        setLiveStates({});
      }
      return;
    }
    if (resp.states) {
      setLiveStates(normalizeLiveStates(resp.states));
    } else if (resp.state && resp.state.pane_id) {
      setLiveStates((prev) => ({
        ...prev,
        [resp.state!.pane_id as string]: normalizeLiveState(resp.state)
      }));
    }
  }

  const LIVE_INSET_PX = 8;

  function getPaneBounds(paneId: string): { x: number; y: number; w: number; h: number } | null {
    const element = document.querySelector(`[data-pane-id="${paneId}"]`) as HTMLElement | null;
    if (!element) return null;
    const body = element.querySelector(".pane-body") as HTMLElement | null;
    if (!body) return null;
    const rect = body.getBoundingClientRect();
    const inset = LIVE_INSET_PX;
    const x = rect.left + inset;
    const y = rect.top + inset;
    const w = Math.max(1, rect.width - inset * 2);
    const h = Math.max(1, rect.height - inset * 2);
    const scale = window.devicePixelRatio || 1;
    return {
      x: Math.round(x * scale),
      y: Math.round(y * scale),
      w: Math.round(w * scale),
      h: Math.round(h * scale)
    };
  }

  async function syncLiveBounds(paneId: string) {
    if (!paneId) return;
    if (closingPanesRef.current.has(paneId)) return;

    const state = liveStatesRef.current[paneId];
    if (!state?.attached) return;

    const bounds = getPaneBounds(paneId);
    if (!bounds) return;

    const key = `${bounds.x},${bounds.y},${bounds.w},${bounds.h}`;
    if (liveBoundsLastSentKeyRef.current[paneId] === key) return;
    if (liveBoundsInFlightRef.current.has(paneId)) return;

    liveBoundsInFlightRef.current.add(paneId);
    try {
      await callLive(
        "live.setBounds",
        { pane_id: paneId, bounds },
        { timeoutMs: 2000, silent: true }
      );
      liveBoundsLastSentKeyRef.current[paneId] = key;
    } finally {
      liveBoundsInFlightRef.current.delete(paneId);
    }
  }


  function queueLiveBoundsSync(paneId: string) {
    liveBoundsPendingRef.current.add(paneId);
    if (liveBoundsRafRef.current !== null) return;
    liveBoundsRafRef.current = window.requestAnimationFrame(() => {
      const pending = Array.from(liveBoundsPendingRef.current);
      liveBoundsPendingRef.current.clear();
      liveBoundsRafRef.current = null;
      for (const id of pending) {
        void syncLiveBounds(id);
      }
    });
  }

  function queueAllLiveBoundsSync() {
    for (const [paneId, state] of Object.entries(liveStatesRef.current)) {
      if (state?.attached) {
        if (closingPanesRef.current.has(paneId)) return;
        queueLiveBoundsSync(paneId);
      }
    }
  }

  async function waitForPaneBounds(paneId: string, timeoutMs = 1000) {
    const started = Date.now();
    while (Date.now() - started < timeoutMs) {
      const bounds = getPaneBounds(paneId);
      if (bounds) return bounds;
      await sleep(50);
    }
    return null;
  }

  async function attachLive(pane: WorkbenchPane, opts?: { url?: string; silent?: boolean }) {
    if (!pane?.pane_id || !pane?.tab_id) return;
    if (closingPanesRef.current.has(pane.pane_id)) return;
    if (closingTabsRef.current.has(pane.tab_id)) return;
    console.debug("ui:attach-live:start pane_id=", pane.pane_id, "tab_id=", pane.tab_id);
    if (!opts?.silent) {
      setLiveError("");
    }
    const bounds = await waitForPaneBounds(pane.pane_id);
    if (closingPanesRef.current.has(pane.pane_id)) return;
    if (closingTabsRef.current.has(pane.tab_id)) return;
    if (!bounds) {
      if (!opts?.silent) {
        setLiveError("Live attach failed: pane bounds unavailable.");
      }
      return;
    }
    const resp = await callLive<LiveStateResponse>("live.attach", {
      pane_id: pane.pane_id,
      tab_id: pane.tab_id,
      bounds
    });
    if (!resp) return;
    if (resp.state?.pane_id) {
      setLiveStates((prev) => ({
        ...prev,
        [resp.state!.pane_id as string]: normalizeLiveState(resp.state)
      }));
    }
    setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "screenshot" }));
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
    await updateTabResumeState(pane.tab_id, "live_loading");
    if (activeTabId !== pane.tab_id) {
      await setActiveTabRaw(pane.tab_id);
    }

    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
    const targetUrl = opts?.url ?? tab?.url_last ?? "";
    const route = parseNavigablePaneRoute(targetUrl);
    if (targetUrl && !isWebPaneRoute(route)) {
      if (!opts?.silent) {
        setLiveError("Live attach is only available for http(s) URLs.");
      }
      await detachLive(pane.pane_id, { skipCache: true });
      return;
    }
    if (targetUrl && isWebPaneRoute(route)) {
      console.debug("ui:attach-live:navigate url=", route.normalized);
      await callLive(
        "live.navigate",
        { pane_id: pane.pane_id, url: route.normalized },
        { timeoutMs: 5000, silent: true }
      );
      await refreshLiveState({ silent: true });
    }
    console.debug("ui:attach-live:done");
  }

  async function ensureLiveForPane(pane: WorkbenchPane, opts?: { url?: string }) {
    if (!pane?.pane_id) return;
    if (liveStates[pane.pane_id]?.attached) return;
    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
    const targetUrl = opts?.url ?? tab?.url_last ?? "";
    const route = parseNavigablePaneRoute(targetUrl);
    if (!isWebPaneRoute(route)) return;
    if (liveAttachPendingRef.current.has(pane.pane_id)) return;
    liveAttachPendingRef.current.add(pane.pane_id);
    try {
      await attachLive(pane, { url: route.normalized, silent: true });
    } finally {
      liveAttachPendingRef.current.delete(pane.pane_id);
    }
  }

  async function detachLive(paneId: string, opts?: { skipCache?: boolean }) {
    setLiveError("");
    if (!paneId) return;
    const prevState = liveStates[paneId];
    const quickResumeEnabled = isPaneQuickResumeEnabledById(paneId);
    if (!opts?.skipCache && quickResumeEnabled && prevState?.attached && prevState.tab_id) {
      const tab = workbenchTabs.find((row) => row.tab_id === prevState.tab_id) || null;
      if (tab) {
        await startOfflineCache(tab, "live_detach", { paneId });
      }
    }
    await callLive("live.detach", { pane_id: paneId });
    await refreshLiveState({ silent: true });
    if (prevState?.tab_id) {
      const tab = workbenchTabs.find((row) => row.tab_id === prevState.tab_id) || null;
      const artifacts = getOfflineArtifacts(tab);
      let nextState = "unloaded";
      if (quickResumeEnabled) {
        if (hasOfflineMhtml(tab)) {
          nextState = "offline_ready";
        } else if (artifacts) {
          nextState = "offline_unavailable";
        }
      }
      await updateTabResumeState(prevState.tab_id, nextState);
    }
  }

  async function detachAllLive(opts?: { skipCache?: boolean }) {
    const paneIds = Object.keys(liveStates);
    for (const paneId of paneIds) {
      await detachLive(paneId, opts);
    }
  }

  async function navigateLive(paneId: string, url: string) {
    const route = parseNavigablePaneRoute(url);
    if (!isWebPaneRoute(route)) {
      await detachLive(paneId, { skipCache: true });
      return;
    }
    const state = liveStates[paneId];
    if (!state?.attached) {
      setLiveError("Live pane is not attached for this pane.");
      return;
    }
    const resp = await callLive<{ ok: boolean }>("live.navigate", {
      pane_id: paneId,
      url: route.normalized
    });
    if (!resp) return;
    await refreshLiveState({ silent: true });
  }

  async function updateWorkspacePrefs(nextPrefs: Record<string, any>) {
    if (!activeWorkspaceId) return;
    const base =
      activeWorkspace?.ui_prefs && typeof activeWorkspace.ui_prefs === "object"
        ? activeWorkspace.ui_prefs
        : {};
    const merged = { ...base, ...nextPrefs };
    setWorkspaces((prev) =>
      prev.map((workspace) =>
        workspace.workspace_id === activeWorkspaceId
          ? { ...workspace, ui_prefs: merged }
          : workspace
      )
    );
    try {
      await nativeCall("workspace.update", {
        workspace_id: activeWorkspaceId,
        ui_prefs: merged
      });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  function toggleSidebarSection(section: "workbench" | "tabs" | "timeline" | "templates") {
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
      const resp = await nativeCall<{ ok: boolean; workspace: WorkbenchWorkspace }>(
        "workspace.create",
        {
          name: autoName,
          set_default: workspaces.length === 0
        },
        { timeoutMs: 15000 }
      );
      console.log("ui:create-workspace:ipc-success workspace_id=", resp.workspace?.workspace_id);
      const workspace = resp.workspace;
      setWorkspaces((prev) => [...prev, workspace]);
      await switchWorkspace(workspace.workspace_id);
      console.log("ui:create-workspace:switched");
    } catch (e) {
      const errMsg = (e as Error).message || "Failed to create workspace";
      console.error("ui:create-workspace:error", errMsg);
      setWorkspaceActionError(errMsg);
    } finally {
      setWorkspaceCreating(false);
    }
  }

  async function renameWorkspace(workspace: WorkbenchWorkspace) {
    const name = window.prompt("Rename workspace", workspace.name);
    if (name === null) return;
    setWorkspaceActionError("");
    try {
      const resp = await nativeCall<{ ok: boolean; workspace: WorkbenchWorkspace }>(
        "workspace.update",
        { workspace_id: workspace.workspace_id, name: name.trim() || workspace.name }
      );
      setWorkspaces((prev) =>
        prev.map((row) => (row.workspace_id === workspace.workspace_id ? resp.workspace : row))
      );
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function copyWorkspace(workspace: WorkbenchWorkspace) {
    const name = window.prompt("Copy workspace as", `Copy of ${workspace.name}`);
    if (name === null) return;
    setWorkspaceActionError("");
    try {
      await nativeCall("workspace.copy", {
        workspace_id: workspace.workspace_id,
        name: name.trim()
      });
      await loadWorkbenchState();
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function deleteWorkspace(workspace: WorkbenchWorkspace) {
    if (!window.confirm(`Delete workspace "${workspace.name}"?`)) return;
    setWorkspaceActionError("");
    try {
      await nativeCall("workspace.delete", { workspace_id: workspace.workspace_id });
      await loadWorkbenchState();
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function setDefaultWorkspace(workspaceId: string) {
    if (!workspaceId) return;
    setWorkspaceActionError("");
    try {
      await nativeCall("workspace.setDefault", { workspace_id: workspaceId });
      await loadWorkbenchState();
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function switchWorkspace(workspaceId: string) {
    if (!workspaceId || workspaceId === activeWorkspaceId) return;
    setWorkspaceActionError("");
    if (Object.keys(liveStates).length) {
      await maybeCacheLiveTab("workspace_switch");
      await detachAllLive({ skipCache: true });
    }
    setActiveWorkspaceId(workspaceId);
    setActiveTabId("");
    setWorkbenchTabs([]);
    setWorkbenchPanes([]);
    setDesktopNodes([]);
    setDesktopEdges([]);
    setPanePreviewModes({});
    setPaneAutoLiveDisabled({});
    setPaneIconMenu(null);
    setOfflineCacheState(null);
    try {
      await nativeCall("workspace.switch", { workspace_id: workspaceId });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    } finally {
      await loadWorkbenchState();
    }
  }

  function findDesktopNodeForPane(pane: WorkbenchPane): DesktopNode | null {
    for (const node of desktopNodes) {
      if (node.node_type !== "pane") continue;
      if (node.node_id === pane.pane_id) return node;
      if (node.source_tab_id && node.source_tab_id === pane.tab_id) return node;
    }
    return null;
  }

  function isPaneQuickResumeEnabled(pane: WorkbenchPane): boolean {
    const node = findDesktopNodeForPane(pane);
    return Boolean(node?.quick_resume_enabled);
  }

  function isPaneQuickResumeEnabledById(paneId: string): boolean {
    const pane = panesRef.current.find((row) => row.pane_id === paneId);
    if (!pane) return false;
    return isPaneQuickResumeEnabled(pane);
  }

  function mergeDesktopNode(row: DesktopNode) {
    setDesktopNodes((prev) => {
      const byId = new Map(prev.map((node) => [node.node_id, node]));
      byId.set(row.node_id, row);
      return Array.from(byId.values()).sort((a, b) => a.z_index - b.z_index);
    });
  }

  function mergeDesktopEdge(row: DesktopEdge) {
    setDesktopEdges((prev) => {
      const byId = new Map(prev.map((edge) => [edge.edge_id, edge]));
      byId.set(row.edge_id, row);
      return Array.from(byId.values()).sort((a, b) => a.created_at_ms - b.created_at_ms);
    });
  }

  async function updateDesktopEdge(edgeId: string, patch: Partial<DesktopEdge>) {
    const existing = desktopEdges.find((edge) => edge.edge_id === edgeId);
    if (!existing) return;
    const action: Record<string, any> = {
      type: "edge.update",
      edge_id: edgeId,
    };
    if (patch.label !== undefined) action.label = patch.label;
    if (patch.source_url !== undefined) action.source_url = patch.source_url;
    if (patch.source_anchor_text !== undefined) action.source_anchor_text = patch.source_anchor_text;
    if (patch.weakened !== undefined) action.weakened = patch.weakened;
    if (patch.broken !== undefined) action.broken = patch.broken;
    try {
      const resp = await nativeCall<{ ok: boolean; edge?: DesktopEdge }>("vnext.applyAction", {
        action,
      });
      if (resp?.ok && resp.edge) {
        mergeDesktopEdge(resp.edge);
      } else {
        mergeDesktopEdge({
          ...existing,
          ...patch,
          updated_at_ms: Date.now(),
        });
      }
    } catch {
      // Keep UI responsive even if persistence fails; this is reconciled on reload.
      mergeDesktopEdge({
        ...existing,
        ...patch,
        updated_at_ms: Date.now(),
      });
    }
  }

  async function createDesktopReferenceEdge(
    openerPane: WorkbenchPane,
    childPane: WorkbenchPane,
    sourceUrl: string,
    anchorText: string
  ) {
    if (!activeWorkspaceId) return;
    const openerTab = workbenchTabs.find((row) => row.tab_id === openerPane.tab_id) ?? null;
    const childTab = workbenchTabs.find((row) => row.tab_id === childPane.tab_id) ?? null;
    const fromNode = await ensureDesktopNodeForPane(openerPane, openerTab);
    const toNode = await ensureDesktopNodeForPane(childPane, childTab);
    if (!fromNode || !toNode) return;

    const label = (anchorText || sourceUrl).trim();
    try {
      const resp = await nativeCall<{ ok: boolean; edge?: DesktopEdge }>("vnext.applyAction", {
        action: {
          type: "edge.create",
          workspace_id: activeWorkspaceId,
          from_node_id: fromNode.node_id,
          to_node_id: toNode.node_id,
          relation_type: "reference",
          label,
          source_url: sourceUrl,
          source_anchor_text: anchorText || null,
          weakened: false,
          broken: false,
        },
      });
      if (resp?.ok && resp.edge) {
        mergeDesktopEdge(resp.edge);
      }
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function reconcileEdgeDriftForTab(tabId: string, currentUrl: string) {
    if (!tabId) return;
    const normalizedCurrent = normalizeUrlInput(currentUrl);
    for (const edge of desktopEdges) {
      if (edge.broken) continue;
      const toNode = desktopNodes.find((node) => node.node_id === edge.to_node_id);
      if (!toNode || toNode.source_tab_id !== tabId) continue;
      const sourceUrl = (edge.source_url || "").trim();
      if (!sourceUrl) continue;
      const normalizedSource = normalizeUrlInput(sourceUrl);
      const shouldWeaken = normalizedCurrent !== normalizedSource;
      if (edge.weakened === shouldWeaken) continue;
      await updateDesktopEdge(edge.edge_id, { weakened: shouldWeaken });
    }
  }

  async function markNodeEdgesBroken(nodeId: string) {
    if (!nodeId) return;
    const related = desktopEdges.filter(
      (edge) => !edge.broken && (edge.from_node_id === nodeId || edge.to_node_id === nodeId)
    );
    for (const edge of related) {
      await updateDesktopEdge(edge.edge_id, { broken: true });
    }
  }

  async function ensureDesktopNodeForPane(
    pane: WorkbenchPane,
    tab: WorkbenchTab | null
  ): Promise<DesktopNode | null> {
    const existing = findDesktopNodeForPane(pane);
    if (existing) return existing;
    if (!activeWorkspaceId) return null;

    const action: Record<string, any> = {
      type: "node.create",
      workspace_id: activeWorkspaceId,
      node_type: "pane",
      state: "open",
      source_tab_id: pane.tab_id,
      title: tab?.title_last || null,
      url: tab?.url_last || null,
      note: pane.note || null,
      color: tab?.color || null,
      quick_resume_enabled: false,
      resume_state: tab?.resume_state || null,
      last_scroll: tab?.last_scroll || null,
      offline_artifacts: tab?.offline_artifacts || null,
      x: pane.x,
      y: pane.y,
      w: pane.w,
      h: pane.h,
      z_index: pane.z_index,
      is_focused: pane.is_focused,
    };
    const resp = await nativeCall<{ ok: boolean; node?: DesktopNode }>(
      "vnext.applyAction",
      { action }
    );
    if (!resp?.ok || !resp.node) return null;
    mergeDesktopNode(resp.node);
    return resp.node;
  }

  async function setPaneLifecycleState(
    pane: WorkbenchPane,
    nextState: "open" | "minimized" | "closed"
  ) {
    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) ?? null;
    const node = await ensureDesktopNodeForPane(pane, tab);
    if (!node) return;
    const resp = await nativeCall<{ ok: boolean; node?: DesktopNode }>(
      "vnext.applyAction",
      {
        action: {
          type: "node.update",
          node_id: node.node_id,
          state: nextState,
          x: pane.x,
          y: pane.y,
          w: pane.w,
          h: pane.h,
          z_index: pane.z_index,
          is_focused: pane.is_focused,
        },
      }
    );
    if (resp?.ok && resp.node) {
      mergeDesktopNode(resp.node);
    }
  }

  async function setPaneQuickResumeEnabled(pane: WorkbenchPane, enabled: boolean) {
    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) ?? null;
    const node = await ensureDesktopNodeForPane(pane, tab);
    if (!node) return;
    const resp = await nativeCall<{ ok: boolean; node?: DesktopNode }>("vnext.applyAction", {
      action: {
        type: "node.update",
        node_id: node.node_id,
        quick_resume_enabled: enabled,
      },
    });
    if (resp?.ok && resp.node) {
      mergeDesktopNode(resp.node);
    } else {
      mergeDesktopNode({ ...node, quick_resume_enabled: enabled, updated_at_ms: Date.now() });
    }
    if (enabled) {
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: true }));
      setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "offline" }));
      if (liveStatesRef.current[pane.pane_id]?.attached) {
        await detachLive(pane.pane_id);
      }
      return;
    }
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
  }

  async function restorePaneFromIcon(
    pane: WorkbenchPane,
    state: "minimized" | "closed",
    openHere = false
  ) {
    setPaneIconMenu(null);
    await setPaneLifecycleState(pane, "open");
    await focusPane(pane.pane_id);
    if (state === "minimized") {
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      queueLiveBoundsSync(pane.pane_id);
      return;
    }
    setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "offline" }));
    if (!openHere) {
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: true }));
      return;
    }
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
    await attachLive(pane);
  }

  // Default URL for new tabs - keeps new panes live on a known destination.
  const DEFAULT_NEW_TAB_URL = "https://www.bing.com/";
  const DEFAULT_PANE_W = 420;
  const DEFAULT_PANE_H = 280;
  const TAB_DRAG_MIME = "application/x-integritellent-tab";
  const POPUP_PANE_CASCADE_OFFSET = 30;

  function screenToWorldPosition(screenX: number, screenY: number) {
    const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
    return {
      x: screenX / zoom + desktopCameraRef.current.x,
      y: screenY / zoom + desktopCameraRef.current.y,
    };
  }

  function centeredPaneWorldPosition() {
    if (!canvasRef.current) {
      return {
        x: desktopCameraRef.current.x + 40,
        y: desktopCameraRef.current.y + 40,
      };
    }
    const bounds = canvasRef.current.getBoundingClientRect();
    const screenX = Math.max(0, (bounds.width - DEFAULT_PANE_W) * 0.5);
    const screenY = Math.max(0, (bounds.height - DEFAULT_PANE_H) * 0.2);
    return screenToWorldPosition(screenX, screenY);
  }

  async function openPopupInCurrentPane(url: string, openerPaneId: string) {
    const openerPane =
      panesRef.current.find((pane) => pane.pane_id === openerPaneId) ??
      workbenchPanes.find((pane) => pane.pane_id === openerPaneId) ??
      null;
    if (!openerPane) {
      await createTabFromPopup(url);
      return;
    }
    await focusPane(openerPane.pane_id);
    await commitAddressForPane(openerPane.pane_id, url);
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [openerPane.pane_id]: false }));
    setActiveSection("Workbench");
  }

  // Create a new tab + pane from a popup interception (target=_blank, window.open, etc.)
  async function createTabFromPopup(
    url: string,
    openerPaneId?: string
  ): Promise<{ tab: WorkbenchTab; pane: WorkbenchPane } | null> {
    console.debug("ui:create-tab-from-popup:start url=", url, "opener=", openerPaneId);
    if (!activeWorkspaceId) {
      // Need to create a workspace first
      try {
        const resp = await nativeCall<{ ok: boolean; workspace: WorkbenchWorkspace }>(
          "workspace.create",
          { name: "New workspace", set_default: workspaces.length === 0 }
        );
        await nativeCall("workspace.switch", { workspace_id: resp.workspace.workspace_id });
        await loadWorkbenchState();
        // Retry with updated state
        return null;
      } catch (e) {
        setWorkspaceActionError((e as Error).message);
        return null;
      }
    }
    setWorkspaceActionError("");
    try {
      // Create tab with the popup URL
      const resp = await nativeCall<{ ok: boolean; tab: WorkbenchTab }>("tab.create", {
        workspace_id: activeWorkspaceId,
        title_last: "New tab",
        url_last: url,
        color: pickTabColor(),
        resume_state: "live_loading"
      });
      const tab = resp.tab;
      console.debug("ui:create-tab-from-popup:created tab_id=", tab.tab_id, "url_last=", tab.url_last);
      setWorkbenchTabs((prev) => [...prev, tab]);

      // Compute pane position near the opener pane (cascaded offset)
      let x = desktopCameraRef.current.x + 40;
      let y = desktopCameraRef.current.y + 40;
      const openerPane = openerPaneId ? workbenchPanes.find((p) => p.pane_id === openerPaneId) : null;
      if (openerPane && canvasRef.current) {
        const bounds = canvasRef.current.getBoundingClientRect();
        const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
        const maxX = desktopCameraRef.current.x + Math.max(0, (bounds.width - DEFAULT_PANE_W - 20) / zoom);
        const maxY = desktopCameraRef.current.y + Math.max(0, (bounds.height - DEFAULT_PANE_H - 20) / zoom);
        x = Math.min(openerPane.x + POPUP_PANE_CASCADE_OFFSET, maxX);
        y = Math.min(openerPane.y + POPUP_PANE_CASCADE_OFFSET, maxY);
        x = Math.max(desktopCameraRef.current.x, x);
        y = Math.max(desktopCameraRef.current.y, y);
      } else if (canvasRef.current) {
        const centered = centeredPaneWorldPosition();
        x = centered.x;
        y = centered.y;
      }

      const paneResp = await nativeCall<{ ok: boolean; pane: WorkbenchPane }>("pane.create", {
        workspace_id: activeWorkspaceId,
        tab_id: tab.tab_id,
        x,
        y,
        w: DEFAULT_PANE_W,
        h: DEFAULT_PANE_H,
        is_focused: true
      });
      const pane = paneResp.pane;
      console.debug("ui:create-tab-from-popup:pane-created pane_id=", pane.pane_id);
      setWorkbenchPanes((prev) => [...prev, pane]);
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());

      // Select the new tab and navigate live
      await selectTab(tab.tab_id, { skipCache: true });
      await focusPane(pane.pane_id);
      await ensureLiveForPane(pane, { url });
      console.debug("ui:create-tab-from-popup:done activeTabId=", tab.tab_id);
      return { tab, pane };
    } catch (e) {
      console.error("ui:create-tab-from-popup:error", e);
      setWorkspaceActionError((e as Error).message);
      return null;
    }
  }

  async function createWorkbenchTab(forceEnvPicker = false) {
    console.debug("ui:create-tab:start");
    if (!activeWorkspaceId) {
      setWorkspaceActionError("Create a workspace first.");
      return;
    }
    if (forceEnvPicker) {
      const target = encodeURIComponent(DEFAULT_NEW_TAB_URL);
      await createTabFromPopup(`app://env/select?target=${target}`);
      return;
    }
    setWorkspaceActionError("");
    try {
      // Create tab with default bing URL so Live is immediately available
      const resp = await nativeCall<{ ok: boolean; tab: WorkbenchTab }>("tab.create", {
        workspace_id: activeWorkspaceId,
        title_last: "New tab",
        url_last: DEFAULT_NEW_TAB_URL,
        color: pickTabColor(),
        resume_state: "live_loading"
      });
      const tab = resp.tab;
      console.debug("ui:create-tab:created tab_id=", tab.tab_id, "url_last=", tab.url_last);
      setWorkbenchTabs((prev) => [...prev, tab]);

      // Auto-create pane for the new tab so Live is immediately available.
      const centered = centeredPaneWorldPosition();
      const x = centered.x;
      const y = centered.y;
      const paneResp = await nativeCall<{ ok: boolean; pane: WorkbenchPane }>("pane.create", {
        workspace_id: activeWorkspaceId,
        tab_id: tab.tab_id,
        x,
        y,
        w: DEFAULT_PANE_W,
        h: DEFAULT_PANE_H,
        is_focused: true
      });
      const pane = paneResp.pane;
      console.debug("ui:create-tab:pane-created pane_id=", pane.pane_id);
      setWorkbenchPanes((prev) => [...prev, pane]);
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());

      // Select the new tab (making it activeTab)
      await selectTab(tab.tab_id, { skipCache: true });
      await focusPane(pane.pane_id);
      await ensureLiveForPane(pane, { url: tab.url_last });
      console.debug("ui:create-tab:done activeTabId=", tab.tab_id);
    } catch (e) {
      console.error("ui:create-tab:error", e);
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function setActiveTabRaw(tabId: string) {
    setActiveTabId(tabId);
    if (!activeWorkspaceId || !tabId) return;
    try {
      await nativeCall("tab.setActive", { workspace_id: activeWorkspaceId, tab_id: tabId });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function selectTab(tabId: string, opts?: { skipCache?: boolean }) {
    if (!tabId || tabId === activeTabId) return;
    await setActiveTabRaw(tabId);
  }

  async function activateTabFromSidebar(tabId: string) {
    if (!tabId) return;
    await selectTab(tabId, { skipCache: true });
    const panesForTab = workbenchPanes.filter((pane) => pane.tab_id === tabId);
    if (panesForTab.length) {
      const openTarget =
        panesForTab.find(
          (pane) =>
            (paneLifecycleStateById.get(pane.pane_id) ||
              paneLifecycleStateById.get(pane.tab_id) ||
              "open") === "open"
        ) ?? null;
      if (openTarget) {
        await focusPane(openTarget.pane_id);
        return;
      }
      const hiddenTarget = panesForTab[0];
      const state =
        (paneLifecycleStateById.get(hiddenTarget.pane_id) ||
          paneLifecycleStateById.get(hiddenTarget.tab_id) ||
          "closed") as "minimized" | "closed";
      await restorePaneFromIcon(hiddenTarget, state, false);
      return;
    }
    const centered = centeredPaneWorldPosition();
    const x = centered.x;
    const y = centered.y;
    await createPaneForTab(tabId, x, y);
  }

  async function updateTabUrl(tabId: string, nextUrl: string) {
    if (!tabId) return;
    setWorkbenchTabs((prev) =>
      prev.map((tab) => (tab.tab_id === tabId ? { ...tab, url_last: nextUrl } : tab))
    );
    try {
      await nativeCall("tab.update", { tab_id: tabId, url_last: nextUrl });
      await reconcileEdgeDriftForTab(tabId, nextUrl);
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function updateTabTitle(tabId: string, nextTitle: string) {
    if (!tabId) return;
    setWorkbenchTabs((prev) =>
      prev.map((tab) => (tab.tab_id === tabId ? { ...tab, title_last: nextTitle } : tab))
    );
    try {
      await nativeCall("tab.update", { tab_id: tabId, title_last: nextTitle });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function updateTabResumeState(tabId: string, resumeState: string) {
    if (!tabId) return;
    setWorkbenchTabs((prev) =>
      prev.map((tab) => (tab.tab_id === tabId ? { ...tab, resume_state: resumeState } : tab))
    );
    try {
      await nativeCall("tab.update", { tab_id: tabId, resume_state: resumeState });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function deleteTab(tabId: string) {
    if (!tabId) return;

    const target = workbenchTabs.find((t) => t.tab_id === tabId);
    if (target && !window.confirm(`Close tab "${target.title_last || "Untitled"}"?`)) return;

    setWorkspaceActionError("");

    const wasActive = activeTabId === tabId;
    const panesToDelete = workbenchPanes.filter((p) => p.tab_id === tabId);
    const paneNodeIdsToDelete = panesToDelete
      .map((pane) => findDesktopNodeForPane(pane)?.node_id)
      .filter((nodeId): nodeId is string => Boolean(nodeId));

    // choose next active tab if needed
    const nextTab = workbenchTabs.find((t) => t.tab_id !== tabId);
    const nextTabId = wasActive ? (nextTab?.tab_id ?? "") : activeTabId;

    // 1) first, mark tab and panes as closing
    closingTabsRef.current.add(tabId);
    for (const p of panesToDelete) {
      closingPanesRef.current.add(p.pane_id);
      liveAttachPendingRef.current.delete(p.pane_id);
      liveBoundsPendingRef.current.delete(p.pane_id);
      liveBoundsInFlightRef.current.delete(p.pane_id);
      delete liveBoundsLastSentKeyRef.current[p.pane_id];
    }

    // 2) remove from UI state immediately
    setWorkbenchPanes((prev) => prev.filter((p) => p.tab_id !== tabId));
    setWorkbenchTabs((prev) => prev.filter((t) => t.tab_id !== tabId));

    setPanePreviewModes((prev) => {
      if (panesToDelete.length === 0) return prev;
      const next = { ...prev };
      for (const p of panesToDelete) delete next[p.pane_id];
      return next;
    });

    setLiveStates((prev) => {
      if (panesToDelete.length === 0) return prev;
      const next = { ...prev };
      for (const p of panesToDelete) delete next[p.pane_id];
      return next;
    });

    setMaximizedPanes((prev) => {
      if (panesToDelete.length === 0) return prev;
      const next = { ...prev };
      for (const p of panesToDelete) delete next[p.pane_id];
      return next;
    });
    setPaneAutoLiveDisabled((prev) => {
      if (panesToDelete.length === 0) return prev;
      const next = { ...prev };
      for (const p of panesToDelete) delete next[p.pane_id];
      return next;
    });
    setDesktopNodes((prev) =>
      prev.filter((row) => !paneNodeIdsToDelete.includes(row.node_id))
    );

    if (wasActive) {
      setActiveTabId(nextTabId);
      // switch active tab in native as well
      if (nextTabId && activeWorkspaceId) {
        void nativeCall("tab.setActive", { workspace_id: activeWorkspaceId, tab_id: nextTabId }).catch(
          () => { }
        );
      }
    }

    // 3) finally, call native to delete panes and tab
    try {
      for (const nodeId of paneNodeIdsToDelete) {
        await markNodeEdgesBroken(nodeId);
      }
      await Promise.all(
        panesToDelete.map((p) => nativeCall("pane.delete", { pane_id: p.pane_id }).catch(() => { }))
      );
      await Promise.all(
        paneNodeIdsToDelete.map((nodeId) =>
          nativeCall("vnext.applyAction", {
            action: {
              type: "node.delete",
              node_id: nodeId,
            },
          }).catch(() => { })
        )
      );
      await nativeCall("tab.delete", { tab_id: tabId });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }


  async function reorderTabs(sourceId: string, targetId: string) {
    if (!activeWorkspaceId) return;
    if (!sourceId || !targetId || sourceId === targetId) return;
    const ordered = [...sortedWorkbenchTabs];
    const fromIndex = ordered.findIndex((tab) => tab.tab_id === sourceId);
    const toIndex = ordered.findIndex((tab) => tab.tab_id === targetId);
    if (fromIndex === -1 || toIndex === -1) return;
    const [moved] = ordered.splice(fromIndex, 1);
    ordered.splice(toIndex, 0, moved);
    const orderedIds = ordered.map((tab) => tab.tab_id);
    setWorkbenchTabs(
      ordered.map((tab, idx) => ({
        ...tab,
        position: idx
      }))
    );
    try {
      await nativeCall("tab.reorder", { workspace_id: activeWorkspaceId, tab_ids: orderedIds });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  function getDraggedTabId(event: React.DragEvent) {
    if (draggingTabIdRef.current) return draggingTabIdRef.current;
    try {
      return (
        event.dataTransfer.getData(TAB_DRAG_MIME) ||
        event.dataTransfer.getData("text/plain")
      );
    } catch {
      return "";
    }
  }

  function handleTabDragStart(tabId: string, event: React.DragEvent) {
    setDraggingTabId(tabId);
    draggingTabIdRef.current = tabId;
    event.dataTransfer.setData(TAB_DRAG_MIME, tabId);
    event.dataTransfer.setData("text/plain", tabId);
    event.dataTransfer.effectAllowed = "copyMove";
  }

  function handleTabDragOver(tabId: string, event: React.DragEvent) {
    const sourceId = getDraggedTabId(event);
    if (!sourceId || sourceId === tabId) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = "move";
    setTabDropTargetId(tabId);
  }

  async function handleTabDrop(tabId: string, event: React.DragEvent) {
    event.preventDefault();
    const sourceId = getDraggedTabId(event);
    if (!sourceId || sourceId === tabId) return;
    await reorderTabs(sourceId, tabId);
    setTabDropTargetId(null);
  }

  function handleTabDragEnd() {
    setDraggingTabId(null);
    setTabDropTargetId(null);
    draggingTabIdRef.current = null;
  }

  async function createPaneForTab(tabId: string, x: number, y: number) {
    if (!activeWorkspaceId || !tabId) return;
    try {
      // Panes are layout instances; multiple panes can point at the same tab.
      const resp = await nativeCall<{ ok: boolean; pane: WorkbenchPane }>("pane.create", {
        workspace_id: activeWorkspaceId,
        tab_id: tabId,
        x,
        y,
        w: DEFAULT_PANE_W,
        h: DEFAULT_PANE_H,
        is_focused: true
      });
      const pane = resp.pane;
      setWorkbenchPanes((prev) => [...prev, pane]);
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());
      await focusPane(pane.pane_id);
      const tab = workbenchTabs.find((row) => row.tab_id === tabId);
      await ensureLiveForPane(pane, { url: tab?.url_last });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  function handleCanvasDragOver(event: React.DragEvent) {
    const tabId = getDraggedTabId(event);
    if (!tabId) return;
    event.preventDefault();
    event.dataTransfer.dropEffect = "copy";
  }

  async function handleCanvasDrop(event: React.DragEvent) {
    event.preventDefault();
    const tabId = getDraggedTabId(event);
    setDraggingTabId(null);
    setTabDropTargetId(null);
    draggingTabIdRef.current = null;
    if (!tabId || !canvasRef.current) return;
    const bounds = canvasRef.current.getBoundingClientRect();
    let x = event.clientX - bounds.left - DEFAULT_PANE_W / 2;
    let y = event.clientY - bounds.top - DEFAULT_PANE_H / 2;
    x = Math.max(0, Math.min(x, bounds.width - DEFAULT_PANE_W));
    y = Math.max(0, Math.min(y, bounds.height - DEFAULT_PANE_H));
    const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
    const worldX = x / zoom + desktopCameraRef.current.x;
    const worldY = y / zoom + desktopCameraRef.current.y;
    await createPaneForTab(tabId, worldX, worldY);
  }

  function toCanvasLocalPoint(clientX: number, clientY: number) {
    if (!canvasRef.current) return null;
    const bounds = canvasRef.current.getBoundingClientRect();
    return {
      x: clientX - bounds.left,
      y: clientY - bounds.top,
    };
  }

  function handleCanvasMouseDown(event: React.MouseEvent<HTMLDivElement>) {
    if (event.button !== 0) return;
    setPaneIconMenu(null);
    const point = toCanvasLocalPoint(event.clientX, event.clientY);
    if (!point) return;

    const shouldPan = isBlankDesktopPress({
      point,
      panes: hitTestPanes,
      icons: hitTestIcons,
      edges: hitTestEdges,
      edgeThresholdPx: 10,
    });
    if (!shouldPan) {
      return;
    }

    desktopPanRef.current = {
      startMouseX: event.clientX,
      startMouseY: event.clientY,
      startCameraX: desktopCameraRef.current.x,
      startCameraY: desktopCameraRef.current.y,
    };
    setDesktopPanActive(true);
    document.body.style.cursor = "grabbing";
    event.preventDefault();
  }

  function handleCanvasWheel(event: React.WheelEvent<HTMLDivElement>) {
    const point = toCanvasLocalPoint(event.clientX, event.clientY);
    if (!point) return;
    const zoomDelta = event.deltaY < 0 ? 1.08 : 0.92;
    setDesktopCamera((prev) => zoomDesktopCameraAt(prev, zoomDelta, point));
    event.preventDefault();
  }

  function isInteractiveTarget(target: EventTarget | null) {
    if (!(target instanceof HTMLElement)) return false;
    return Boolean(target.closest("button, input, textarea, select, .pane-title, .tab-title"));
  }

  function clearPaneHeaderClickTimer() {
    if (paneHeaderClickTimerRef.current !== null) {
      window.clearTimeout(paneHeaderClickTimerRef.current);
      paneHeaderClickTimerRef.current = null;
    }
  }

  function clearPaneHeaderEdit() {
    clearPaneHeaderClickTimer();
    paneHeaderEditRef.current = { kind: "none" };
    setPaneHeaderEdit({ kind: "none" });
  }

  function isPaneHeaderEditing(paneId: string) {
    const edit = paneHeaderEditRef.current;
    return edit.kind !== "none" && edit.pane_id === paneId;
  }

  function clearTabTitleEdit() {
    tabTitleEditRef.current = null;
    setTabTitleEdit(null);
  }

  function beginTabTitleEdit(tab: WorkbenchTab) {
    if (!tab?.tab_id) return;
    // For tab editing, edit the URL (like pane editing)
    const initial = tab.url_last || "";
    const next: TabTitleEdit = {
      tab_id: tab.tab_id,
      value: initial,
      original: initial
    };
    tabTitleEditRef.current = next;
    setTabTitleEdit(next);
  }

  function updateTabTitleEditValue(value: string) {
    setTabTitleEdit((prev) => {
      if (!prev) return prev;
      const next = { ...prev, value };
      tabTitleEditRef.current = next;
      return next;
    });
  }

  async function commitTabTitleEdit() {
    const edit = tabTitleEditRef.current;
    if (!edit) return;
    const normalized = normalizeUrlInput(edit.value);
    if (!normalized || normalized === edit.original) {
      clearTabTitleEdit();
      return;
    }
    clearTabTitleEdit();
    await updateTabUrl(edit.tab_id, normalized);
    // If tab is live in any pane, navigate
    for (const [paneId, state] of Object.entries(liveStatesRef.current)) {
      if (state?.attached && state.tab_id === edit.tab_id) {
        await navigateLive(paneId, normalized);
        break;
      }
    }
  }

  function beginPaneAddressEdit(pane: WorkbenchPane, tab: WorkbenchTab | null) {
    if (!pane?.pane_id) return;
    const initial = tab?.url_last || "";
    const next: PaneHeaderEdit = {
      kind: "address",
      pane_id: pane.pane_id,
      value: initial
    };
    paneHeaderEditRef.current = next;
    setPaneHeaderEdit(next);
    void focusPane(pane.pane_id);
  }

  function beginPaneNoteEdit(pane: WorkbenchPane) {
    if (!pane?.pane_id) return;
    const initial = typeof pane.note === "string" ? pane.note : "";
    const next: PaneHeaderEdit = {
      kind: "note",
      pane_id: pane.pane_id,
      value: initial
    };
    paneHeaderEditRef.current = next;
    setPaneHeaderEdit(next);
    void focusPane(pane.pane_id);
  }

  function updatePaneHeaderEditValue(value: string) {
    setPaneHeaderEdit((prev) => {
      if (prev.kind === "none") return prev;
      const next = { ...prev, value };
      paneHeaderEditRef.current = next;
      return next;
    });
  }

  async function commitAddressForPane(paneId: string, rawValue: string) {
    if (!paneId) return;
    const normalized = normalizeUrlInput(rawValue);
    if (!normalized) return;
    const pane = panesRef.current.find((item) => item.pane_id === paneId);
    if (!pane?.tab_id) return;
    const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id);
    if (tab?.url_last === normalized) return;
    await updateTabUrl(pane.tab_id, normalized);
    const paneLive = liveStatesRef.current[paneId];
    if (paneLive?.attached && paneLive.tab_id === pane.tab_id) {
      await navigateLive(paneId, normalized);
    }
  }

  async function commitPaneAddressEdit() {
    const edit = paneHeaderEditRef.current;
    if (edit.kind !== "address") return;
    clearPaneHeaderEdit();
    await commitAddressForPane(edit.pane_id, edit.value);
  }

  async function updatePaneNote(paneId: string, note: string) {
    if (!paneId) return;
    setWorkbenchPanes((prev) =>
      prev.map((pane) => (pane.pane_id === paneId ? { ...pane, note } : pane))
    );
    try {
      await nativeCall("pane.update", { pane_id: paneId, note });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function commitPaneNoteEdit() {
    const edit = paneHeaderEditRef.current;
    if (edit.kind !== "note") return;
    const paneId = edit.pane_id;
    const currentNote =
      panesRef.current.find((pane) => pane.pane_id === paneId)?.note ?? "";
    clearPaneHeaderEdit();
    if (currentNote === edit.value) return;
    await updatePaneNote(paneId, edit.value);
  }

  function handlePaneTitleClick(
    event: React.MouseEvent,
    pane: WorkbenchPane,
    tab: WorkbenchTab | null
  ) {
    event.stopPropagation();
    if (paneHeaderEditRef.current.kind !== "none") return;
    clearPaneHeaderClickTimer();
    void focusPane(pane.pane_id);
    // Delay single-click to avoid conflicting with double-click note editing.
    paneHeaderClickTimerRef.current = window.setTimeout(() => {
      paneHeaderClickTimerRef.current = null;
      if (paneHeaderEditRef.current.kind !== "none") return;
      beginPaneAddressEdit(pane, tab);
    }, 200);
  }

  function handlePaneTitleDoubleClick(event: React.MouseEvent, pane: WorkbenchPane) {
    event.stopPropagation();
    // Double-click should cancel the pending single-click timer.
    clearPaneHeaderClickTimer();
    beginPaneNoteEdit(pane);
  }

  function handlePaneHeaderMouseDown(event: React.MouseEvent, pane: WorkbenchPane) {
    if (isPaneHeaderEditing(pane.pane_id)) return;
    if (isInteractiveTarget(event.target)) return;
    startPaneDrag(event, pane, "move");
  }

  function startPaneDrag(
    event: React.MouseEvent,
    pane: WorkbenchPane,
    mode: "move" | "resize"
  ) {
    if (event.button !== 0) return;
    event.stopPropagation();
    dragStateRef.current = {
      pane_id: pane.pane_id,
      mode,
      startMouseX: event.clientX,
      startMouseY: event.clientY,
      startX: pane.x,
      startY: pane.y,
      startW: pane.w,
      startH: pane.h,
      lastX: pane.x,
      lastY: pane.y,
      lastW: pane.w,
      lastH: pane.h
    };
    document.body.style.userSelect = "none";
    void focusPane(pane.pane_id);
  }

  async function persistPaneLayout(pane: WorkbenchPane) {
    try {
      await nativeCall("pane.update", {
        pane_id: pane.pane_id,
        x: pane.x,
        y: pane.y,
        w: pane.w,
        h: pane.h
      });
      await syncLiveBounds(pane.pane_id);
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function focusPane(paneId: string) {
    if (!activeWorkspaceId || !paneId) return;
    const target = panesRef.current.find((item) => item.pane_id === paneId);
    if (target?.tab_id && target.tab_id !== activeTabId) {
      await setActiveTabRaw(target.tab_id);
    }
    setWorkbenchPanes((prev) => {
      const maxZ = prev.reduce((acc, item) => Math.max(acc, item.z_index), 0);
      return prev.map((item) =>
        item.pane_id === paneId
          ? { ...item, is_focused: true, z_index: maxZ + 1 }
          : { ...item, is_focused: false }
      );
    });
    try {
      await nativeCall("pane.focus", { workspace_id: activeWorkspaceId, pane_id: paneId });
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }

  async function deletePane(paneId: string) {
    if (!paneId) return;
    setWorkspaceActionError("");
    if (paneIconMenu?.paneId === paneId) {
      setPaneIconMenu(null);
    }
    const pane = panesRef.current.find((item) => item.pane_id === paneId) || null;
    const node = pane ? findDesktopNodeForPane(pane) : null;

    // 1)first marking as closing，block ensure/attach/bounds
    closingPanesRef.current.add(paneId);

    // 2) clean local pending（to avoid attach/bounds）
    liveAttachPendingRef.current.delete(paneId);
    liveBoundsPendingRef.current.delete(paneId);
    liveBoundsInFlightRef.current.delete(paneId);
    delete liveBoundsLastSentKeyRef.current[paneId];

    // 3) remove from UI state
    setWorkbenchPanes((prev) => prev.filter((p) => p.pane_id !== paneId));
    setPanePreviewModes((prev) => {
      if (!(paneId in prev)) return prev;
      const next = { ...prev };
      delete next[paneId];
      return next;
    });
    setLiveStates((prev) => {
      if (!(paneId in prev)) return prev;
      const next = { ...prev };
      delete next[paneId];
      return next;
    });
    setMaximizedPanes((prev) => {
      if (!(paneId in prev)) return prev;
      const next = { ...prev };
      delete next[paneId];
      return next;
    });
    setPaneAutoLiveDisabled((prev) => {
      if (!(paneId in prev)) return prev;
      const next = { ...prev };
      delete next[paneId];
      return next;
    });

    // 4) finally call native to delete
    try {
      if (node) {
        await markNodeEdgesBroken(node.node_id);
      }
      await nativeCall("pane.delete", { pane_id: paneId });
      if (node) {
        await nativeCall("vnext.applyAction", {
          action: {
            type: "node.delete",
            node_id: node.node_id,
          },
        });
      }
      setDesktopNodes((prev) => prev.filter((row) => row.node_id !== node?.node_id));
    } catch (e) {
      setWorkspaceActionError((e as Error).message);
    }
  }


  async function minimizePane(pane: WorkbenchPane) {
    setPaneIconMenu(null);
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
    await setPaneLifecycleState(pane, "minimized");
    const state = liveStatesRef.current[pane.pane_id];
    if (state?.attached) {
      await callLive("live.setBounds", {
        pane_id: pane.pane_id,
        bounds: { x: 0, y: 0, w: 1, h: 1 },
        visible: false,
      }, { silent: true, timeoutMs: 1200 });
    }
  }

  async function closePaneToIcon(pane: WorkbenchPane) {
    setPaneIconMenu(null);
    await detachLive(pane.pane_id, { skipCache: !isPaneQuickResumeEnabled(pane) });
    setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: true }));
    setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "offline" }));
    await setPaneLifecycleState(pane, "closed");
  }

  async function toggleMaximizePane(pane: WorkbenchPane) {
    if (!canvasRef.current) return;
    const stored = maximizedPanes[pane.pane_id];
    if (stored) {
      setMaximizedPanes((prev) => {
        const next = { ...prev };
        delete next[pane.pane_id];
        return next;
      });
      const restored = { ...pane, ...stored };
      setWorkbenchPanes((prev) =>
        prev.map((row) => (row.pane_id === pane.pane_id ? restored : row))
      );
      await persistPaneLayout(restored);
      return;
    }

    const bounds = canvasRef.current.getBoundingClientRect();
    const nextW = Math.max(1, bounds.width);
    const nextH = Math.max(1, bounds.height);
    setMaximizedPanes((prev) => ({
      ...prev,
      [pane.pane_id]: { x: pane.x, y: pane.y, w: pane.w, h: pane.h }
    }));
    const maximized = {
      ...pane,
      x: desktopCameraRef.current.x,
      y: desktopCameraRef.current.y,
      w: nextW,
      h: nextH,
    };
    setWorkbenchPanes((prev) =>
      prev.map((row) => (row.pane_id === pane.pane_id ? maximized : row))
    );
    await persistPaneLayout(maximized);
  }

  const tabContent = (() => {
    switch (activeSection) {
      case "Workbench": {
        const hasWorkspace = Boolean(activeWorkspaceId);
        return (
          <div className="workbench-shell">
            {workbenchLoading ? (
              <div className="workbench-banner">Loading workbench...</div>
            ) : null}
            {workbenchError ? (
              <div className="workbench-banner error">{workbenchError}</div>
            ) : null}
            {liveError ? <div className="workbench-banner error">{liveError}</div> : null}
            {!hasWorkspace ? (
              <div className="workbench-empty">
                <div className="workbench-empty-title">Create your first workspace</div>
                <div className="muted">
                  Workspaces store tabs, panes, and offline cache state.
                </div>
                <button
                  onClick={() => void createWorkspace()}
                  disabled={workspaceCreating}
                >
                  {workspaceCreating ? "Creating..." : "Create workspace"}
                </button>
                {workspaceActionError ? (
                  <div className="muted" style={{ marginTop: 8, color: "#ef4444" }}>
                    {workspaceActionError}
                  </div>
                ) : null}
              </div>
            ) : (
              <div
                className={`workbench-canvas ${draggingTabId ? "dragging" : ""} ${desktopPanActive ? "panning" : ""}`}
                ref={canvasRef}
                onDragOver={handleCanvasDragOver}
                onDrop={(event) => void handleCanvasDrop(event)}
                onMouseDown={handleCanvasMouseDown}
                onWheel={handleCanvasWheel}
              >
                {renderableDesktopEdges.length ? (
                  <svg className="desktop-edge-layer" aria-hidden="true">
                    {renderableDesktopEdges.map((edge) => (
                      <g
                        key={edge.id}
                        className={`desktop-edge ${edge.weakened ? "weakened" : ""} ${edge.broken ? "broken" : ""}`}
                      >
                        <title>{edge.timeTitle}</title>
                        <line
                          x1={edge.from.x}
                          y1={edge.from.y}
                          x2={edge.to.x}
                          y2={edge.to.y}
                        />
                        {edge.label ? (
                          <text
                            x={(edge.from.x + edge.to.x) * 0.5}
                            y={(edge.from.y + edge.to.y) * 0.5}
                          >
                            {edge.timeLabel ? `${edge.label} · ${edge.timeLabel}` : edge.label}
                          </text>
                        ) : null}
                      </g>
                    ))}
                  </svg>
                ) : null}
                {iconWorkbenchPanes.map(({ pane, state }) => {
                  const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) || null;
                  const paneScreen = worldToScreen({ x: pane.x, y: pane.y }, desktopCamera);
                  const title = (typeof pane.note === "string" && pane.note.trim())
                    ? pane.note
                    : tab?.title_last || tab?.url_last || "Pane";
                  return (
                    <button
                      key={`icon_${pane.pane_id}`}
                      className={`pane-icon ${state}`}
                      style={{ left: paneScreen.x, top: paneScreen.y, zIndex: pane.z_index + 2000 }}
                      title={title}
                      onClick={() => void restorePaneFromIcon(pane, state)}
                      onContextMenu={(event) => {
                        event.preventDefault();
                        setPaneIconMenu({
                          paneId: pane.pane_id,
                          state,
                          x: event.clientX,
                          y: event.clientY,
                        });
                      }}
                    >
                      <span className="pane-icon-title">{title}</span>
                    </button>
                  );
                })}
                {openWorkbenchPanes.map((pane) => {
                  const paneScreen = worldToScreen({ x: pane.x, y: pane.y }, desktopCamera);
                  const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) || null;
                  const resumeState = getEffectiveResumeState(tab);
                  const paneLive = liveStates[pane.pane_id] ?? null;
                  const isLivePane = Boolean(paneLive?.attached);
                  const isMaximized = Boolean(maximizedPanes[pane.pane_id]);
                  const canBack = Boolean(paneLive?.attached && paneLive.can_back);
                  const canForward = Boolean(paneLive?.attached && paneLive.can_forward);
                  const canReload = Boolean(paneLive?.attached);
                  const backTitle = !paneLive?.attached
                    ? "Back disabled: pane is not live."
                    : canBack
                      ? "Back"
                      : "No back history.";
                  const forwardTitle = !paneLive?.attached
                    ? "Forward disabled: pane is not live."
                    : canForward
                      ? "Forward"
                      : "No forward history.";
                  const reloadTitle = !paneLive?.attached
                    ? "Reload disabled: pane is not live."
                    : "Reload";
                  const artifacts = getOfflineArtifacts(tab);
                  const route = parseNavigablePaneRoute(tab?.url_last || "");
                  const isWebRoute = isWebPaneRoute(route);
                  const isInternalRoute = route.kind === "internal";
                  const isPluginRoute = route.kind === "plugin";
                  const screenshotRel =
                    artifacts && typeof artifacts.screenshot_relpath === "string"
                      ? artifacts.screenshot_relpath
                      : "";
                  const screenshotUrl =
                    screenshotRel && activeWorkspaceId
                      ? offlineAssetUrl(activeWorkspaceId, screenshotRel)
                      : "";
                  const canOfflinePreview =
                    isWebRoute &&
                    resumeState === "offline_ready" &&
                    artifacts &&
                    typeof artifacts.mhtml_relpath === "string";
                  const previewMode = panePreviewModes[pane.pane_id] ?? "screenshot";
                  const showOfflinePreview =
                    Boolean(canOfflinePreview) &&
                    previewMode === "offline" &&
                    !isLivePane &&
                    Boolean(activeWorkspaceId);
                  const paneNote = typeof pane.note === "string" ? pane.note : "";
                  const routeTitle =
                    route.kind === "internal"
                      ? `app://${route.page}`
                      : route.kind === "plugin"
                        ? `plugin://${route.pluginId}`
                        : "Untitled tab";
                  const paneTitleText = tab?.title_last || routeTitle;
                  const paneDisplayName =
                    paneNote.trim().length > 0 ? paneNote : paneTitleText;
                  const isAddressEditing =
                    paneHeaderEdit.kind === "address" && paneHeaderEdit.pane_id === pane.pane_id;
                  const isNoteEditing =
                    paneHeaderEdit.kind === "note" && paneHeaderEdit.pane_id === pane.pane_id;
                  const isHeaderEditing = isAddressEditing || isNoteEditing;
                  const quickResumeEnabled = isPaneQuickResumeEnabled(pane);
                  const quickResumeTitle = quickResumeEnabled
                    ? "Quick Resume enabled (click to disable)"
                    : "Quick Resume disabled (click to enable)";
                  const showLiveAttach = isWebRoute && !isLivePane;
                  const showPreviewToggle = Boolean(canOfflinePreview) && !isLivePane;
                  const previewToggleTitle = showOfflinePreview
                    ? "Show screenshot"
                    : "Offline preview";
                  return (
                    <div
                      key={pane.pane_id}
                      className={`pane ${pane.is_focused ? "focused" : ""} ${isLivePane ? "live" : ""
                        }`}
                      style={{
                        left: paneScreen.x,
                        top: paneScreen.y,
                        width: pane.w,
                        height: pane.h,
                        zIndex: pane.z_index
                      }}
                      data-pane-id={pane.pane_id}
                      onMouseDown={() => void focusPane(pane.pane_id)}
                    >
                      <div
                        className={`pane-header ${isHeaderEditing ? "editing" : ""}`}
                        onMouseDown={(event) => handlePaneHeaderMouseDown(event, pane)}
                      >
                        {isAddressEditing ? (
                          <div className="pane-address-line">
                            <input
                              ref={paneHeaderEditInputRef}
                              className="pane-address-input"
                              value={
                                paneHeaderEdit.kind === "address" ? paneHeaderEdit.value : ""
                              }
                              onChange={(event) => updatePaneHeaderEditValue(event.target.value)}
                              onKeyDown={(event) => {
                                if (event.key === "Enter") {
                                  event.preventDefault();
                                  void commitPaneAddressEdit();
                                } else if (event.key === "Escape") {
                                  event.preventDefault();
                                  clearPaneHeaderEdit();
                                }
                              }}
                              onBlur={() => {
                                // Blur submits to match address editing behavior elsewhere in the app.
                                void commitPaneAddressEdit();
                              }}
                              onMouseDown={(event) => event.stopPropagation()}
                              spellCheck={false}
                              aria-label="Enter address"
                              placeholder="https://example.com"
                            />
                          </div>
                        ) : null}
                        {!isAddressEditing ? (
                          <div className="pane-header-left">
                          <span
                            className="pane-color"
                            style={{ background: tab?.color || "#94a3b8" }}
                          />
                          {isNoteEditing ? (
                            <input
                              ref={paneHeaderEditInputRef}
                              className="pane-note-input"
                              value={paneHeaderEdit.kind === "note" ? paneHeaderEdit.value : ""}
                              onChange={(event) => updatePaneHeaderEditValue(event.target.value)}
                              onKeyDown={(event) => {
                                if (event.key === "Enter") {
                                  event.preventDefault();
                                  void commitPaneNoteEdit();
                                } else if (event.key === "Escape") {
                                  event.preventDefault();
                                  clearPaneHeaderEdit();
                                }
                              }}
                              onBlur={() => {
                                void commitPaneNoteEdit();
                              }}
                              onMouseDown={(event) => event.stopPropagation()}
                              spellCheck={false}
                              aria-label="Edit pane note"
                              placeholder="Add note"
                            />
                          ) : (
                            <span
                              className="pane-title"
                              onClick={(event) => handlePaneTitleClick(event, pane, tab)}
                              onDoubleClick={(event) => handlePaneTitleDoubleClick(event, pane)}
                              title={paneDisplayName}
                            >
                              {paneDisplayName}
                            </span>
                          )}
                          </div>
                        ) : null}
                        {!isAddressEditing ? (
                          <div className="pane-header-center">
                          <span className="pane-nav-wrap" title={backTitle}>
                            <button
                              className="pane-nav-button"
                              aria-label="Back"
                              disabled={!canBack}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                if (!canBack) return;
                                void focusPane(pane.pane_id);
                                void callLiveForPane(pane.pane_id, "live.back", {}, { timeoutMs: 2000 });
                              }}
                            >
                              <span className="pane-nav-icon" aria-hidden="true">&#8592;</span>
                            </button>
                          </span>
                          <span className="pane-nav-wrap" title={forwardTitle}>
                            <button
                              className="pane-nav-button"
                              aria-label="Forward"
                              disabled={!canForward}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                if (!canForward) return;
                                void focusPane(pane.pane_id);
                                void callLiveForPane(pane.pane_id, "live.forward", {}, { timeoutMs: 2000 });
                              }}
                            >
                              <span className="pane-nav-icon" aria-hidden="true">&#8594;</span>
                            </button>
                          </span>
                          <span className="pane-nav-wrap" title={reloadTitle}>
                            <button
                              className="pane-nav-button"
                              aria-label="Reload"
                              disabled={!canReload}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                if (!canReload) return;
                                void focusPane(pane.pane_id);
                                void callLiveForPane(pane.pane_id, "live.reload", {}, { timeoutMs: 2000 });
                              }}
                            >
                              <span className="pane-nav-icon" aria-hidden="true">&#8635;</span>
                            </button>
                          </span>
                          </div>
                        ) : null}
                        {!isAddressEditing ? (
                          <div className="pane-header-right">
                          {pluginToolbarItems.length ? (
                            <button
                              className="pane-control-button"
                              aria-label="Plugin toolbar action"
                              title={pluginToolbarItems[0].item.label || "Plugin Action"}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                const first = pluginToolbarItems[0];
                                void executePluginMenuAction(first.pluginId, first.item, pane);
                              }}
                            >
                              <span className="pane-control-icon" aria-hidden="true">PLG</span>
                            </button>
                          ) : null}
                          {isWebRoute ? (
                            <button
                              className={`pane-control-button ${quickResumeEnabled ? "active" : ""}`}
                              aria-label="Toggle Quick Resume"
                              title={quickResumeTitle}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                void focusPane(pane.pane_id);
                                void setPaneQuickResumeEnabled(pane, !quickResumeEnabled);
                              }}
                            >
                              <span className="pane-control-icon" aria-hidden="true">QR</span>
                            </button>
                          ) : null}
                          {showLiveAttach ? (
                            <button
                              className="pane-control-button"
                              aria-label="Live view"
                              title="Live view"
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                void focusPane(pane.pane_id);
                                void attachLive(pane);
                              }}
                            >
                              <span className="pane-control-icon" aria-hidden="true">&#9654;</span>
                            </button>
                          ) : null}
                          {showPreviewToggle ? (
                            <button
                              className="pane-control-button"
                              aria-label={previewToggleTitle}
                              title={previewToggleTitle}
                              onMouseDown={(event) => event.stopPropagation()}
                              onClick={(event) => {
                                event.stopPropagation();
                                void focusPane(pane.pane_id);
                                setPanePreviewModes((prev) => ({
                                  ...prev,
                                  [pane.pane_id]:
                                    previewMode === "offline" ? "screenshot" : "offline"
                                }));
                              }}
                            >
                              <span className="pane-control-icon" aria-hidden="true">&#9729;</span>
                            </button>
                          ) : null}
                          <button
                            className="pane-control-button"
                            aria-label="Minimize"
                            title="Minimize"
                            onMouseDown={(event) => event.stopPropagation()}
                            onClick={(event) => {
                              event.stopPropagation();
                              void minimizePane(pane);
                            }}
                          >
                            <span className="pane-control-icon" aria-hidden="true">&#8211;</span>
                          </button>
                          <button
                            className="pane-control-button"
                            aria-label={isMaximized ? "Restore" : "Maximize"}
                            title={isMaximized ? "Restore" : "Maximize"}
                            onMouseDown={(event) => event.stopPropagation()}
                            onClick={(event) => {
                              event.stopPropagation();
                              void toggleMaximizePane(pane);
                            }}
                          >
                            {isMaximized ? (
                              <span className="pane-control-icon" aria-hidden="true">&#9632;</span>
                            ) : (
                              <span className="pane-control-icon" aria-hidden="true">&#9633;</span>
                            )}
                          </button>
                          <button
                            className="pane-control-button close"
                            aria-label="Close pane"
                            title="Close pane"
                            onMouseDown={(event) => event.stopPropagation()}
                            onClick={(event) => {
                              event.stopPropagation();
                              void closePaneToIcon(pane);
                            }}
                          >
                            <span className="pane-control-icon" aria-hidden="true">&#10005;</span>
                          </button>
                        </div>
                        ) : null}
                      </div>
                      <div
                        className={`pane-body ${showOfflinePreview ? "offline-preview" : ""} ${isLivePane ? "live-active" : ""}`}
                        onClick={() => {
                          if (canOfflinePreview && !isLivePane) {
                            setPanePreviewModes((prev) => ({
                              ...prev,
                              [pane.pane_id]: "offline"
                            }));
                          }
                        }}
                      >
                        {/* When live is attached, don't render screenshot/preview underneath - native browser overlays this area */}
                        {isLivePane ? null : isInternalRoute && route.kind === "internal" ? (
                          renderInternalPane({
                            paneId: pane.pane_id,
                            tabId: pane.tab_id,
                            route,
                            workspaces: workspaces.map((workspace) => ({
                              workspace_id: workspace.workspace_id,
                              name: workspace.name,
                              is_default: workspace.is_default,
                            })),
                            activeWorkspaceId,
                            onSwitchWorkspace: (workspaceId) => {
                              void switchWorkspace(workspaceId);
                            },
                            onCreateWorkspace: () => {
                              void createWorkspace();
                            },
                            environments: environments.map((env) => ({
                              env_id: env.env_id,
                              name: env.name,
                              is_default: env.is_default,
                            })),
                            paneEnvId: paneEnvBindings[pane.pane_id] || defaultEnvId,
                            onCreateEnvironment: (name) => {
                              void createEnvironment(name);
                            },
                            onSetDefaultEnvironment: (envId) => {
                              void setDefaultEnvironment(envId);
                            },
                            onBindPaneEnvironment: (paneId, envId) => {
                              void bindPaneToEnvironment(paneId, envId);
                            },
                            onOpenUrlInEnvironment: (envId, targetUrl) => {
                              void openUrlInEnvironment(envId, targetUrl);
                            },
                            uiSettings: {
                              search_engine_url_template: searchEngineUrlTemplate,
                              search_engine_presets: [...SEARCH_ENGINE_PRESETS],
                              max_query_chars: maxQueryChars,
                              link_open_mode: linkOpenMode,
                              locale: uiLocale,
                              supported_locales: supportedLocales,
                              settings_schema_version: settingsSchemaVersion
                            },
                            onUpdateSearchEngineTemplate: (value) => {
                              void updateSearchEngineUrlTemplate(value);
                            },
                            onUpdateMaxQueryChars: (value) => {
                              void updateMaxQueryCharsSetting(value);
                            },
                            onUpdateLinkOpenMode: (value) => {
                              void updateLinkOpenModeSetting(value);
                            },
                            onUpdateLocale: (value) => {
                              void updateLocaleSetting(value);
                            }
                          })
                        ) : isPluginRoute && route.kind === "plugin" ? (
                          renderPluginPane({
                            paneId: pane.pane_id,
                            tabId: pane.tab_id,
                            route,
                          }, pluginCatalog, t)
                        ) : showOfflinePreview && tab && activeWorkspaceId ? (
                          <>
                            <iframe
                              className="pane-offline-frame"
                              title={`Offline preview ${tab.tab_id}`}
                              src={offlinePreviewUrl(activeWorkspaceId, tab)}
                            />
                            <div className="pane-offline-banner">
                              <span>Offline preview</span>
                            </div>
                          </>
                        ) : (
                          <>
                            {screenshotUrl ? (
                              <img
                                className="pane-screenshot"
                                src={screenshotUrl}
                                alt="Offline screenshot"
                              />
                            ) : (
                              <div className="pane-empty muted">No preview yet</div>
                            )}
                          </>
                        )}
                      </div>
                      <div
                        className="pane-resize"
                        onMouseDown={(event) => startPaneDrag(event, pane, "resize")}
                      />
                    </div>
                  );
                })}
                {paneIconMenu ? (
                  <div
                    className="pane-icon-menu"
                    style={{ left: paneIconMenu.x, top: paneIconMenu.y }}
                    onMouseDown={(event) => event.stopPropagation()}
                    onMouseLeave={() => setPaneIconMenu(null)}
                  >
                    <button
                      onClick={() => {
                        const target = workbenchPanes.find((row) => row.pane_id === paneIconMenu.paneId);
                        if (target) {
                          void restorePaneFromIcon(target, paneIconMenu.state, false);
                        }
                      }}
                    >
                      Open
                    </button>
                    <button
                      onClick={() => {
                        const target = workbenchPanes.find((row) => row.pane_id === paneIconMenu.paneId);
                        if (target) {
                          void restorePaneFromIcon(target, paneIconMenu.state, true);
                        }
                      }}
                    >
                      Open Here
                    </button>
                    {pluginContextItems.map(({ pluginId, item }) => (
                      <button
                        key={`plugin-context-${pluginId}-${item.id}`}
                        onClick={() => {
                          const target = workbenchPanes.find((row) => row.pane_id === paneIconMenu.paneId);
                          if (target) {
                            void executePluginMenuAction(pluginId, item, target);
                          }
                          setPaneIconMenu(null);
                        }}
                      >
                        {item.label}
                      </button>
                    ))}
                    <button
                      onClick={() => {
                        const target = workbenchPanes.find((row) => row.pane_id === paneIconMenu.paneId);
                        if (target) {
                          void closePaneToIcon(target);
                        }
                      }}
                    >
                      Delete
                    </button>
                    <button
                      className="danger"
                      onClick={() => {
                        const target = workbenchPanes.find((row) => row.pane_id === paneIconMenu.paneId);
                        if (target) {
                          void deletePane(target.pane_id);
                        }
                        setPaneIconMenu(null);
                      }}
                    >
                      Permanently Delete
                    </button>
                  </div>
                ) : null}
                {!openWorkbenchPanes.length && !iconWorkbenchPanes.length ? (
                  <div className="workbench-empty canvas-empty">
                    <div className="workbench-empty-title">Drag a tab into the canvas</div>
                    <div className="muted">
                      Click a tab to restore its pane or drop to create a new one.
                    </div>
                  </div>
                ) : null}
              </div>
            )}
          </div>
        );
      }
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
                    setActiveSection("Settings");
                    setSettingsSection("Share Defaults");
                  }}
                >
                  Export Template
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
                          Tabs: <span className="mono">{entry.tab_count ?? "-"}</span> · Panes:{" "}
                          <span className="mono">{entry.pane_count ?? "-"}</span>
                        </div>
                        <div className="template-meta">
                          Includes:{" "}
                          <span className="mono">{templateIncludesLabel(entry)}</span>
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
                          Tabs: <span className="mono">{entry.tab_count ?? "-"}</span> · Panes:{" "}
                          <span className="mono">{entry.pane_count ?? "-"}</span>
                        </div>
                        <div className="template-meta">
                          Includes:{" "}
                          <span className="mono">{templateIncludesLabel(entry)}</span>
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
            label: "Settings schema version",
            value: settingsSchemaVersion > 0 ? String(settingsSchemaVersion) : ""
          },
          { label: "UI locale", value: uiLocale },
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
                  {settingsLabels[section]}
                </button>
              ))}
            </div>
            <div className="settings-content">
              {settingsSection === "About" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>About</div>
                    <div className="spacer" />
                    <button
                      onClick={() => {
                        void refreshBuildInfo();
                        void loadUiSettings();
                      }}
                      disabled={buildInfoLoading}
                    >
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

                      {/* Render: show effective + allow switching preferred backend */}
                      <div className="about-row">
                        <span className="muted">Render</span>
                        <span
                          className="about-value"
                          style={{
                            display: "flex",
                            justifyContent: "flex-end",
                            alignItems: "center",
                            gap: 10,
                            flexWrap: "wrap"
                          }}
                        >
                          <span className="mono" title="Effective backend for this run">
                            {renderEffective || "-"}
                          </span>

                          <select
                            value={renderBackend}
                            onChange={(e) => void updateRenderBackend(e.target.value as RenderBackend)}
                            title="Preferred backend (takes effect after restart)"
                            style={{ width: 220 }}
                          >
                            <option value="auto">auto</option>
                            <option value="d3d11on12">d3d11on12</option>
                            <option value="gl">gl</option>
                            <option value="d3d11">d3d11</option>
                          </select>

                          <span className="muted" style={{ whiteSpace: "nowrap" }}>
                            {renderRestartNeeded ? "Saved. Restart to apply." : "Restart required"}
                          </span>
                        </span>
                      </div>
                      <div className="about-row">
                        <span className="muted">
                          {t("settings.locale.label", "Language")}
                        </span>
                        <span
                          className="about-value"
                          style={{
                            display: "flex",
                            justifyContent: "flex-end",
                            alignItems: "center",
                            gap: 10,
                            flexWrap: "wrap"
                          }}
                        >
                          <select
                            value={uiLocale}
                            onChange={(e) => void updateLocaleSetting(e.target.value)}
                            title={t(
                              "settings.locale.description",
                              "UI language (requires restart)"
                            )}
                            style={{ width: 220 }}
                          >
                            {supportedLocales.map((locale) => (
                              <option key={locale} value={locale}>
                                {locale}
                              </option>
                            ))}
                          </select>
                          <span className="muted" style={{ whiteSpace: "nowrap" }}>
                            {localeRestartNeeded
                              ? t(
                                "settings.locale.restart_required",
                                "Saved. Restart to apply."
                              )
                              : t("settings.locale.restart_hint", "Restart required")}
                          </span>
                        </span>
                      </div>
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
                    <div>Support Bundle</div>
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
              {settingsSection === "Share Defaults" ? (
                <div className="card">
                  <div className="workspace-header">
                    <div>Share Defaults</div>
                    <div className="spacer" />
                    <button onClick={() => void exportShareTemplate()} disabled={shareExporting}>
                      {shareExporting ? "Exporting..." : "Export Template"}
                    </button>
                  </div>
                  <div className="muted" style={{ marginTop: 6 }}>
                    Export Workbench canvas state. Sensitive fields default OFF and are remembered.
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
                  <div className="share-options">
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={shareIncludeUrls}
                        onChange={(e) => requestShareToggle("include_urls", e.target.checked)}
                      />
                      <span>Include URLs (sanitized)</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={shareIncludeScroll}
                        onChange={(e) =>
                          requestShareToggle("include_scroll", e.target.checked)
                        }
                      />
                      <span>Include scroll restore</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={shareIncludeScreenshot}
                        onChange={(e) =>
                          requestShareToggle("include_screenshot", e.target.checked)
                        }
                      />
                      <span>Include screenshots</span>
                    </label>
                    <label className="checkbox">
                      <input
                        type="checkbox"
                        checked={shareIncludeMhtml}
                        onChange={(e) =>
                          requestShareToggle("include_mhtml", e.target.checked)
                        }
                      />
                      <span>Include MHTML offline preview</span>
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
              {settingsSection === "Privacy" ? (
                <div className="settings-stack">
                  <div className="card">
                    <div className="workspace-header">
                      <div>Privacy</div>
                    </div>
                    <div className="muted" style={{ marginTop: 6 }}>
                      Template exports default to privacy-safe settings. Enable URLs, scroll,
                      screenshots, or MHTML in Share Defaults only when you intend to share them.
                    </div>
                  </div>
                  <div className="card">
                    <div className="workspace-header">
                      <div>Storage Governance</div>
                      <div className="spacer" />
                      <span className="muted">
                        {storageGovernance?.degraded_mode ? "Degraded mode active" : "Normal"}
                      </span>
                    </div>
                    <div className="field-row" style={{ marginTop: 10 }}>
                      <label className="field" style={{ minWidth: 220 }}>
                        <span className="muted">Global quota (MB)</span>
                        <input
                          type="number"
                          min={1}
                          value={storageGlobalLimitMbDraft}
                          onChange={(e) => setStorageGlobalLimitMbDraft(e.target.value)}
                        />
                      </label>
                      <label className="field" style={{ minWidth: 220 }}>
                        <span className="muted">GC interval (hours)</span>
                        <input
                          type="number"
                          min={1}
                          value={storageGcIntervalHoursDraft}
                          onChange={(e) => setStorageGcIntervalHoursDraft(e.target.value)}
                        />
                      </label>
                      <button onClick={() => void applyStorageGovernanceSettings()} disabled={storageBusy}>
                        Apply
                      </button>
                    </div>
                    <div className="field-row" style={{ marginTop: 10, alignItems: "flex-start" }}>
                      <div
                        style={{
                          width: 120,
                          height: 120,
                          borderRadius: "50%",
                          border: "1px solid rgba(15, 23, 42, 0.18)",
                          background: storagePieBackground,
                          flexShrink: 0
                        }}
                      />
                      <div style={{ flex: 1 }}>
                        <div className="muted">
                          Used: {formatBytes(storageTotalBytes)} /{" "}
                          {formatBytes(storageGovernance?.global_limit_bytes ?? 0)}
                        </div>
                        <div className="muted" style={{ marginTop: 4 }}>
                          Over quota: {storageOverQuota ? "yes" : "no"}
                        </div>
                        <div style={{ marginTop: 8, display: "grid", gap: 4 }}>
                          {storageCategoryEntries.map(([category, bytes], idx) => (
                            <div key={category} style={{ display: "flex", gap: 8, alignItems: "center" }}>
                              <span
                                style={{
                                  width: 10,
                                  height: 10,
                                  borderRadius: 999,
                                  background: storagePieColors[idx % storagePieColors.length],
                                  display: "inline-block"
                                }}
                              />
                              <span className="mono" style={{ minWidth: 180 }}>
                                {category}
                              </span>
                              <span>{formatBytes(bytes)}</span>
                            </div>
                          ))}
                          {!storageCategoryEntries.length ? (
                            <div className="muted">No tracked storage yet.</div>
                          ) : null}
                        </div>
                      </div>
                    </div>
                    <div className="field-row" style={{ marginTop: 12 }}>
                      <button onClick={() => void runStorageGc(true, false)} disabled={storageBusy}>
                        Run GC Now
                      </button>
                      <button
                        className="danger"
                        onClick={() => void runStorageGc(false, true)}
                        disabled={storageBusy}
                      >
                        Ignore GC (enter degraded)
                      </button>
                      <button onClick={() => void refreshStorageGovernance()} disabled={storageBusy}>
                        Refresh
                      </button>
                    </div>
                    {storageCandidates.length ? (
                      <div className="muted" style={{ marginTop: 10 }}>
                        GC candidates:{" "}
                        {storageCandidates.slice(0, 4).map((item) => item.category).join(", ")}
                        {storageCandidates.length > 4 ? "..." : ""}
                      </div>
                    ) : null}
                    {storageError ? <div className="muted" style={{ marginTop: 8 }}>{storageError}</div> : null}
                  </div>
                </div>
              ) : null}
              {settingsSection === "Plugins" ? (
                <div className="settings-stack">
                  <div className="card">
                    <div className="workspace-header">
                      <div>Plugins</div>
                      <div className="spacer" />
                      <button onClick={() => void loadPluginRegistry()}>Refresh</button>
                    </div>
                    {pluginWarning ? (
                      <div className="muted" style={{ marginTop: 8 }}>{pluginWarning}</div>
                    ) : null}
                    {plugins.length ? (
                      <div className="template-list" style={{ marginTop: 12 }}>
                        {plugins.map((plugin) => {
                          const properties = plugin.settings_schema?.properties ?? {};
                          const values = pluginSettingsById[plugin.plugin_id] ?? plugin.settings ?? {};
                          return (
                            <div key={plugin.plugin_id} className="template-card">
                              <div className="template-title">{plugin.name}</div>
                              <div className="muted">{plugin.plugin_id} · v{plugin.version}</div>
                              <div className="template-meta">
                                Commands: {(plugin.commands ?? []).length} · Panes: {(plugin.panes ?? []).length}
                              </div>
                              {Object.entries(properties).map(([key, field]) => {
                                const value = values[key] ?? field.default ?? "";
                                if (field.type === "boolean") {
                                  return (
                                    <label key={`${plugin.plugin_id}-${key}`} className="checkbox" style={{ marginTop: 8 }}>
                                      <input
                                        type="checkbox"
                                        checked={Boolean(value)}
                                        onChange={(event) =>
                                          void updatePluginSetting(plugin.plugin_id, key, event.target.checked)
                                        }
                                      />
                                      <span>{key}</span>
                                    </label>
                                  );
                                }
                                if (field.type === "number" || field.type === "integer") {
                                  return (
                                    <label key={`${plugin.plugin_id}-${key}`} className="share-field" style={{ marginTop: 8 }}>
                                      <span className="muted">{key}</span>
                                      <input
                                        type="number"
                                        value={String(value)}
                                        onChange={(event) => {
                                          const raw = event.target.value;
                                          const parsed =
                                            field.type === "integer" ? parseInt(raw, 10) : parseFloat(raw);
                                          if (Number.isFinite(parsed)) {
                                            void updatePluginSetting(plugin.plugin_id, key, parsed);
                                          }
                                        }}
                                      />
                                    </label>
                                  );
                                }
                                return (
                                  <label key={`${plugin.plugin_id}-${key}`} className="share-field" style={{ marginTop: 8 }}>
                                    <span className="muted">{key}</span>
                                    <input
                                      value={String(value)}
                                      onChange={(event) =>
                                        void updatePluginSetting(plugin.plugin_id, key, event.target.value)
                                      }
                                    />
                                  </label>
                                );
                              })}
                            </div>
                          );
                        })}
                      </div>
                    ) : (
                      <div className="muted" style={{ marginTop: 8 }}>
                        {t("plugin.none_loaded", "No plugins loaded. Place plugin manifests under")}{" "}
                        <span className="mono">plugins/</span>.
                      </div>
                    )}
                  </div>
                </div>
              ) : null}
              {settingsSection === "Developer" ? (
                <div className="settings-stack">
                  <div className="card">
                    <div className="workspace-header">
                      <div>Developer mode</div>
                      <div className="spacer" />
                      {developerModeForced ? (
                        <span className="muted">--dev-ui</span>
                      ) : null}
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
                  {effectiveDeveloperMode ? (
                    <>
                      <div className="card">
                        <div className="workspace-header">
                          <div>Offline cache</div>
                        </div>
                        <div className="muted" style={{ marginTop: 6 }}>
                          Max MHTML size in MB. Larger pages store screenshots only.
                        </div>
                        <div className="field-row" style={{ marginTop: 10 }}>
                          <input
                            type="number"
                            min={1}
                            value={offlineCacheMaxMbDraft}
                            onChange={(e) => setOfflineCacheMaxMbDraft(e.target.value)}
                          />
                          <button
                            onClick={() => {
                              const parsed = parseInt(offlineCacheMaxMbDraft, 10);
                              if (Number.isFinite(parsed)) {
                                void updateOfflineCacheMaxMb(parsed);
                              }
                            }}
                          >
                            Apply
                          </button>
                        </div>
                      </div>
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
                            element: <span className="mono">{rebuild.element_name}</span> ·
                            reason: <span className="mono">{rebuild.reason}</span>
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
                                return rebuildFilter
                                  ? text.includes(rebuildFilter.toLowerCase())
                                  : true;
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
                        <div
                          style={{ display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }}
                        >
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
                    </>
                  ) : null}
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
      if (!activeWorkspaceId) {
        throw new Error("Select a workspace to export.");
      }
      const params: Record<string, any> = {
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
        title: "Select Integritellent Share",
        filter_name: "Integritellent Share",
        filter_pattern: "*.integrishare;*.integritellent-template.zip"
      });
      if (pick.canceled || !pick.path) {
        return;
      }
      const importWorkspaceLayout = window.confirm(
        "Import workspace layout?\nOK = import workspace layout\nCancel = skip workspace layout"
      );
      const importEnvMetadata = window.confirm(
        "Import environment metadata?\nOK = import env metadata\nCancel = skip env metadata"
      );
      let importOfflineAssets = false;
      let importWorkspaceSnapshots = false;
      let importPaneSnapshots = false;
      if (importWorkspaceLayout) {
        importOfflineAssets = window.confirm(
          "Import offline assets (MHTML/screenshots) with workspace layout?\nOK = import\nCancel = skip"
        );
        importWorkspaceSnapshots = window.confirm(
          "Import workspace snapshots?\nOK = import\nCancel = skip"
        );
        importPaneSnapshots = window.confirm(
          "Import pane snapshots?\nOK = import\nCancel = skip"
        );
      }

      const selectedContentTypes: string[] = [];
      if (importWorkspaceLayout) selectedContentTypes.push("workspace_layout");
      if (importEnvMetadata) selectedContentTypes.push("env_metadata");
      if (importOfflineAssets) selectedContentTypes.push("offline_assets");
      if (importWorkspaceSnapshots) selectedContentTypes.push("snapshots_workspace");
      if (importPaneSnapshots) selectedContentTypes.push("snapshots_pane");

      if (!selectedContentTypes.length) {
        setShareImportError("Import canceled: no content type selected.");
        return;
      }

      const workspaceConflictPolicy: "copy" | "overwrite" = importWorkspaceLayout &&
          window.confirm(
            "Workspace name conflict policy:\nOK = overwrite existing workspace with same name\nCancel = import as new copy"
          )
        ? "overwrite"
        : "copy";
      const envConflictPolicy: "copy" | "overwrite" = importEnvMetadata &&
          window.confirm(
            "Environment conflict policy:\nOK = overwrite existing environment with same name/id\nCancel = import as new copy"
          )
        ? "overwrite"
        : "copy";

      await importTemplateZip(pick.path, {
        selectedContentTypes,
        workspaceConflictPolicy,
        envConflictPolicy
      });
    } catch (e) {
      setShareImportError((e as Error).message);
    } finally {
      setShareImporting(false);
    }
  }

  async function importTemplateZip(zipPath: string, options?: ShareImportOptions) {
    const resp = await nativeCall<ShareImportResponse>("share.importTemplateSafe", {
      zip_path: zipPath,
      selected_content_types: options?.selectedContentTypes ?? [],
      workspace_conflict_policy: options?.workspaceConflictPolicy ?? "copy",
      env_conflict_policy: options?.envConflictPolicy ?? "copy"
    });
    const importedTypes = Array.isArray(resp.imported_content_types)
      ? resp.imported_content_types
      : [];
    setShareImportBanner(
      importedTypes.length
        ? `Imported share contents: ${importedTypes.join(", ")}`
        : "Imported share."
    );
    if (resp.workspace_id) {
      await nativeCall("workspace.switch", { workspace_id: resp.workspace_id });
      await loadWorkbenchState();
      setActiveSection("Workbench");
    }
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

  async function updateLocaleSetting(nextLocaleValue: string) {
    const nextLocale = normalizeLocale(nextLocaleValue);
    if (nextLocale === uiLocale) return;
    const prevLocale = uiLocale;
    const prevSchemaVersion = settingsSchemaVersion;
    setUiLocale(nextLocale);
    setLocaleRestartNeeded(true);
    try {
      const resp = await nativeCall<UiSettingsResponse>("app.setUiSettings", {
        locale: nextLocale
      });
      const normalized = normalizeLocale(
        typeof resp.locale === "string" ? resp.locale : nextLocale
      );
      setUiLocale(normalized);
      if (typeof resp.settings_schema_version === "number") {
        setSettingsSchemaVersion(Math.max(0, Math.floor(resp.settings_schema_version)));
      }
    } catch {
      setUiLocale(prevLocale);
      setSettingsSchemaVersion(prevSchemaVersion);
      setLocaleRestartNeeded(false);
    }
  }

  async function updateSearchEngineUrlTemplate(nextTemplate: string) {
    const sanitized = nextTemplate.trim() || DEFAULT_SEARCH_ENGINE_URL_TEMPLATE;
    const prev = searchEngineUrlTemplate;
    setSearchEngineUrlTemplate(sanitized);
    try {
      await nativeCall("app.setUiSettings", { search_engine_url_template: sanitized });
    } catch {
      setSearchEngineUrlTemplate(prev);
    }
  }

  async function updateMaxQueryCharsSetting(nextCap: number) {
    const prev = maxQueryChars;
    const sanitized = Math.max(64, Math.min(4096, Math.floor(nextCap)));
    setMaxQueryChars(sanitized);
    try {
      await nativeCall("app.setUiSettings", { max_query_chars: sanitized });
    } catch {
      setMaxQueryChars(prev);
    }
  }

  async function updateLinkOpenModeSetting(nextMode: LinkOpenMode) {
    const mode: LinkOpenMode = nextMode === "here" ? "here" : "child";
    const prev = linkOpenMode;
    setLinkOpenMode(mode);
    try {
      await nativeCall("app.setUiSettings", { link_open_mode: mode });
    } catch {
      setLinkOpenMode(prev);
    }
  }

  async function persistDockMru(next: string[]) {
    const normalized = Array.from(new Set(next.filter((item) => item && item.trim().length > 0)))
      .slice(0, 40);
    setDockMru(normalized);
    try {
      await nativeCall("app.setUiSettings", { dock_mru: normalized });
    } catch {
      // Ignore persistence failures; the in-memory MRU still improves ranking this session.
    }
  }

  async function refreshStorageGovernance() {
    try {
      const resp = await nativeCall<StorageGovernanceResponse>("storage.getGovernance");
      if (resp.storage_governance) {
        setStorageGovernance(resp.storage_governance);
      }
      if (resp.usage) {
        setStorageUsage(resp.usage);
      }
      setStorageOverQuota(Boolean(resp.over_quota));
      setStorageCandidates(Array.isArray(resp.candidates) ? resp.candidates : []);
    } catch (e) {
      setStorageError((e as Error).message);
    }
  }

  async function applyStorageGovernanceSettings() {
    setStorageBusy(true);
    setStorageError("");
    try {
      const globalLimitMb = Math.max(1, parseInt(storageGlobalLimitMbDraft || "0", 10) || 2048);
      const gcIntervalHours = Math.max(1, parseInt(storageGcIntervalHoursDraft || "0", 10) || 24);
      const next: StorageGovernanceSettings = {
        ...(storageGovernance ?? {}),
        global_limit_bytes: globalLimitMb * 1024 * 1024,
        gc_interval_hours: gcIntervalHours
      };
      await nativeCall("app.setUiSettings", { storage_governance: next });
      await refreshStorageGovernance();
    } catch (e) {
      setStorageError((e as Error).message);
    } finally {
      setStorageBusy(false);
    }
  }

  async function runStorageGc(approve: boolean, ignore: boolean) {
    setStorageBusy(true);
    setStorageError("");
    try {
      await nativeCall<StorageGovernanceResponse>("storage.runGc", {
        approve,
        ignore
      });
      await refreshStorageGovernance();
      await loadUiSettings();
    } catch (e) {
      setStorageError((e as Error).message);
    } finally {
      setStorageBusy(false);
    }
  }

  async function rememberDockCommand(commandId: string) {
    if (!commandId) return;
    const next = [commandId, ...dockMru.filter((id) => id !== commandId)];
    await persistDockMru(next);
  }

  function closeDockPanel() {
    setDockOpen(false);
    setDockQuery("");
    setDockActiveIndex(0);
  }

  async function runDockCommand(command: DockCommand | null) {
    if (!command) return;
    await rememberDockCommand(command.id);
    await command.run();
    closeDockPanel();
  }

  async function submitDockQuery() {
    setDockNotice("");
    if (rankedDockCommands.length) {
      const candidate = rankedDockCommands[dockActiveIndex] ?? rankedDockCommands[0];
      await runDockCommand(candidate);
      return;
    }

    const built = buildNavigationQuery(dockQuery, maxQueryChars);
    if (!built.queryForNav) return;
    if (built.truncated && !dockTruncateNoticeShown) {
      setDockNotice(
        `Query was truncated to ${built.maxChars} chars. You can change this in app://settings.`
      );
      setDockTruncateNoticeShown(true);
    }

    if (isLikelyUrlInput(built.queryForNav)) {
      const normalized = normalizeUrlInput(built.queryForNav);
      await rememberDockCommand("open-url");
      await createTabFromPopup(normalized);
      closeDockPanel();
      return;
    }

    const searchUrl = applySearchEngineTemplate(
      searchEngineUrlTemplate,
      built.queryForNav
    );
    await rememberDockCommand("search-web");
    await createTabFromPopup(searchUrl);
    closeDockPanel();
  }

  async function updateOfflineCacheMaxMb(nextValue: number) {
    const prev = offlineCacheMaxMb;
    const sanitized = Math.max(1, nextValue);
    setOfflineCacheMaxMb(sanitized);
    setOfflineCacheMaxMbDraft(String(sanitized));
    try {
      await nativeCall("app.setUiSettings", {
        offline_cache_max_mhtml_mb: sanitized
      });
    } catch {
      setOfflineCacheMaxMb(prev);
      setOfflineCacheMaxMbDraft(String(prev));
    }
  }

  function currentShareDefaults(): ShareDefaults {
    return {
      include_urls: shareIncludeUrls,
      include_scroll: shareIncludeScroll,
      include_screenshot: shareIncludeScreenshot,
      include_mhtml: shareIncludeMhtml
    };
  }
  async function updateRenderBackend(next: RenderBackend) {
    const prev = renderBackend;
    setRenderBackend(next);
    setRenderRestartNeeded(true);
    try {
      await nativeCall("app.setUiSettings", { render_backend: next });
    } catch {
      setRenderBackend(prev);
      setRenderRestartNeeded(false);
    }
  }

  async function updateRenderAutoFallback(next: boolean) {
    const prev = renderAutoFallback;
    setRenderAutoFallback(next);
    setRenderRestartNeeded(true);
    try {
      await nativeCall("app.setUiSettings", { render_auto_fallback: next });
    } catch {
      setRenderAutoFallback(prev);
      setRenderRestartNeeded(false);
    }
  }

  async function applyShareDefaults(next: ShareDefaults) {
    const prev = currentShareDefaults();
    setShareIncludeUrls(next.include_urls);
    setShareIncludeScroll(next.include_scroll);
    setShareIncludeScreenshot(next.include_screenshot);
    setShareIncludeMhtml(next.include_mhtml);
    try {
      await nativeCall("app.setUiSettings", { share_defaults: next });
    } catch {
      setShareIncludeUrls(prev.include_urls);
      setShareIncludeScroll(prev.include_scroll);
      setShareIncludeScreenshot(prev.include_screenshot);
      setShareIncludeMhtml(prev.include_mhtml);
    }
  }

  async function updateShareSensitiveAck(next: boolean) {
    const prev = shareSensitivePromptAck;
    setShareSensitivePromptAck(next);
    try {
      await nativeCall("app.setUiSettings", { share_sensitive_prompt_ack: next });
    } catch {
      setShareSensitivePromptAck(prev);
    }
  }

  function requestShareToggle(key: keyof ShareDefaults, value: boolean) {
    if (value && !shareSensitivePromptAck) {
      setSharePendingToggle({ key, value });
      setShareSensitivePromptOpen(true);
      return;
    }
    const next = { ...currentShareDefaults(), [key]: value };
    void applyShareDefaults(next as ShareDefaults);
  }

  async function confirmShareSensitivePrompt(confirmed: boolean) {
    const pending = sharePendingToggle;
    setSharePendingToggle(null);
    setShareSensitivePromptOpen(false);
    if (!confirmed || !pending) {
      setShareSensitivePromptDontAsk(false);
      return;
    }
    const next = { ...currentShareDefaults(), [pending.key]: pending.value };
    await applyShareDefaults(next as ShareDefaults);
    if (shareSensitivePromptDontAsk) {
      await updateShareSensitiveAck(true);
    }
    setShareSensitivePromptDontAsk(false);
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
    await openUrlFromExternal(nextUrl);
  }

  async function openUrlFromExternal(nextUrl: string) {
    const url = nextUrl.trim();
    if (!url) return;
    setLiveError("");
    try {
      let workspaceId = activeWorkspaceId;
      if (!workspaceId) {
        const resp = await nativeCall<{ ok: boolean; workspace: WorkbenchWorkspace }>(
          "workspace.create",
          {
            name: "New workspace",
            set_default: workspaces.length === 0
          }
        );
        workspaceId = resp.workspace.workspace_id;
        await nativeCall("workspace.switch", { workspace_id: workspaceId });
      }
      if (!workspaceId) return;

      let tabId = activeTabId;
      if (!tabId) {
        const resp = await nativeCall<{ ok: boolean; tab: WorkbenchTab }>("tab.create", {
          workspace_id: workspaceId,
          title_last: "New tab",
          url_last: url,
          color: pickTabColor(),
          resume_state: "live_loading"
        });
        tabId = resp.tab.tab_id;
      } else {
        await nativeCall("tab.update", { tab_id: tabId, url_last: url });
      }
      if (!tabId) return;

      await nativeCall("tab.setActive", { workspace_id: workspaceId, tab_id: tabId });

      let paneId = workbenchPanes.find((pane) => pane.tab_id === tabId)?.pane_id;
      if (!paneId) {
        const centered = centeredPaneWorldPosition();
        const x = centered.x;
        const y = centered.y;
        const resp = await nativeCall<{ ok: boolean; pane: WorkbenchPane }>("pane.create", {
          workspace_id: workspaceId,
          tab_id: tabId,
          x,
          y,
          w: DEFAULT_PANE_W,
          h: DEFAULT_PANE_H,
          is_focused: true
        });
        paneId = resp.pane.pane_id;
        await bindPaneToEnvironment(paneId, effectiveDefaultEnvId());
      } else {
        await nativeCall("pane.focus", { workspace_id: workspaceId, pane_id: paneId });
      }

      await loadWorkbenchState();
      setActiveSection("Workbench");
      await sleep(120);
      if (paneId) {
        const pane = { pane_id: paneId, tab_id: tabId } as WorkbenchPane;
        await attachLive(pane, { url });
      }
    } catch (e) {
      setLiveError((e as Error).message);
    }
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

  async function copyDiagnostics(
    kind: "freeze" | "reindex" | "offline_cache",
    payload: any
  ) {
    // Best-effort diagnostics that work even when DevTools is gated.
    let tail: any = null;
    try {
      tail = await nativeCall<any>("tailLogs", {
        max_lines: 250,
        filter:
          kind === "freeze" ? "Freeze" : kind === "reindex" ? "Reindex" : "OfflineCache"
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

  async function startOfflineCache(
    tab: WorkbenchTab,
    reason: string,
    opts?: { timeoutMs?: number; paneId?: string }
  ) {
    if (!activeWorkspaceId || !tab.tab_id) return null;
    const paneId = opts?.paneId ?? activePane?.pane_id ?? "";
    const paneLive = paneId ? liveStates[paneId] : null;
    if (!paneId || !paneLive?.attached || paneLive.tab_id !== tab.tab_id) {
      setLiveError("Freeze requires the tab to be live in the active pane.");
      return null;
    }
    if (offlineCacheState?.state === "running") {
      setLiveError("Freeze already running.");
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
      const start = await nativeCall<{ ok: boolean; op_id: string }>("offline.cacheNow", {
        workspace_id: activeWorkspaceId,
        tab_id: tab.tab_id,
        pane_id: paneId,
        url: paneLive?.url || tab.url_last || "",
        reason,
        max_mhtml_mb: offlineCacheMaxMb,
        capture_scroll: true,
        capture_mhtml: true,
        capture_screenshot: true
      });
      opId = start.op_id;
      setOfflineCacheState((prev) =>
        prev ? { ...prev, op_id: start.op_id } : prev
      );
      const final = await waitForOp(
        start.op_id,
        (st) => {
          if (offlineCacheRunRef.current === runToken) {
            setOfflineCacheState((prev) => (prev ? { ...prev, status: st } : prev));
          }
        },
        {
          timeoutMs: opts?.timeoutMs ?? 30_000,
          pollMs: 300,
          shouldAbort: () => offlineCacheRunRef.current !== runToken
        }
      );
      if (final.state !== "success") {
        const msg = final.error || final.message || "Freeze failed";
        setOfflineCacheState((prev) =>
          prev ? { ...prev, state: "failed", error: msg, status: final } : prev
        );
        return final;
      }
      setOfflineCacheState((prev) =>
        prev ? { ...prev, state: "success", status: final } : prev
      );
      return final;
    } catch (e) {
      if (e instanceof OpCancelledError) {
        setOfflineCacheState((prev) =>
          prev ? { ...prev, state: "canceled", error: "Freeze canceled" } : prev
        );
      } else if (e instanceof OpTimedOutError) {
        setOfflineCacheState((prev) =>
          prev ? { ...prev, state: "timeout", error: "Freeze timed out" } : prev
        );
      } else {
        setOfflineCacheState((prev) =>
          prev ? { ...prev, state: "failed", error: (e as Error).message } : prev
        );
      }
      return null;
    } finally {
      if (opId) {
        await loadWorkbenchState();
      }
    }
  }

  async function cancelOfflineCache() {
    if (!offlineCacheState?.op_id) return;
    offlineCacheRunRef.current++;
    try {
      await nativeCall("offline.cancel", { op_id: offlineCacheState.op_id });
    } catch {
      // ignore
    }
    setOfflineCacheState((prev) =>
      prev ? { ...prev, state: "canceled", error: "Freeze canceled" } : prev
    );
  }

  async function maybeCacheLiveTab(reason: string, paneId?: string) {
    const targetPaneId = paneId ?? activePane?.pane_id ?? "";
    const state = targetPaneId ? liveStates[targetPaneId] : null;
    if (!state?.attached || !state.tab_id) return;
    const tab = workbenchTabs.find((row) => row.tab_id === state.tab_id);
    if (!tab) return;
    try {
      await startOfflineCache(tab, reason, { paneId: targetPaneId });
    } catch {
      // handled in startOfflineCache
    }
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

  async function createPaneSnapshot(pane: WorkbenchPane, note = "") {
    try {
      const resp = await nativeCall<{ ok: boolean; snapshot_id?: string }>("pane.createSnapshot", {
        pane_id: pane.pane_id,
        note: note || undefined
      });
      const snapshotId = resp?.snapshot_id ?? "";
      if (snapshotId) {
        setDockNotice(`Pane snapshot created: ${shortText(snapshotId, 12)}`);
      } else {
        setDockNotice("Pane snapshot created.");
      }
      return snapshotId;
    } catch (e) {
      const message = (e as Error).message;
      setDockNotice(`Pane snapshot failed: ${message}`);
      throw e;
    }
  }

  async function restoreLatestPaneSnapshot(pane: WorkbenchPane) {
    try {
      const listResp = await nativeCall<{
        ok: boolean;
        rows?: Array<{
          snapshot_id?: string;
          created_at_ms?: number;
          updated_at_ms?: number;
        }>;
      }>("pane.listSnapshots", {
        pane_id: pane.pane_id
      });
      const rows = Array.isArray(listResp.rows) ? listResp.rows : [];
      if (!rows.length) {
        setDockNotice("No pane snapshots found for active pane.");
        return;
      }
      rows.sort((a, b) => {
        const aTs = a.updated_at_ms ?? a.created_at_ms ?? 0;
        const bTs = b.updated_at_ms ?? b.created_at_ms ?? 0;
        return bTs - aTs;
      });
      const latestId = rows[0]?.snapshot_id ?? "";
      if (!latestId) {
        setDockNotice("No valid pane snapshot id found.");
        return;
      }
      await nativeCall("pane.restoreSnapshot", {
        pane_id: pane.pane_id,
        snapshot_id: latestId
      });
      await loadWorkbenchState();
      setDockNotice(`Restored pane snapshot: ${shortText(latestId, 12)}`);
    } catch (e) {
      setDockNotice(`Pane snapshot restore failed: ${(e as Error).message}`);
      throw e;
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

  const contentClassName =
    activeSection === "Workbench" ? "content workbench-content" : "content";

  return (
    <div className="app">
      <div className="app-shell">
        <aside className="sidebar">
          <div className="sidebar-header">
            <div className="brand">
              <div className="brand-title">Integritellent</div>
              <div className="brand-subtitle">Public v0</div>
            </div>
            {effectiveDeveloperMode ? <span className="dev-pill">Developer</span> : null}
          </div>
          <div className="sidebar-block workspace-switcher">
            <div className="sidebar-block-header">
              <div className="sidebar-title">Workspaces</div>
              <button
                className="mini-button"
                onClick={() => void createWorkspace()}
                disabled={workspaceCreating}
              >
                {workspaceCreating ? "..." : "New"}
              </button>
            </div>
            <input
              value={workspaceSearch}
              onChange={(e) => setWorkspaceSearch(e.target.value)}
              placeholder="Search workspaces"
            />
            <div className="workspace-list">
              {filteredWorkspaces.map((workspace) => {
                const isActive = workspace.workspace_id === activeWorkspaceId;
                const lastOpened = workspace.last_opened_at_ms
                  ? formatTs(workspace.last_opened_at_ms)
                  : "";
                return (
                  <div
                    key={workspace.workspace_id}
                    className={`workspace-item ${isActive ? "active" : ""}`}
                  >
                    <button
                      className="workspace-select"
                      onClick={() => void switchWorkspace(workspace.workspace_id)}
                    >
                      <span className="workspace-name">{workspace.name}</span>
                      {workspace.is_default ? (
                        <span className="workspace-badge">Default</span>
                      ) : null}
                    </button>
                    <div className="workspace-meta muted">
                      {lastOpened ? `Opened ${lastOpened}` : "Not opened yet"}
                    </div>
                    <div className="workspace-actions">
                      <button onClick={() => void renameWorkspace(workspace)}>Rename</button>
                      <button onClick={() => void copyWorkspace(workspace)}>Copy</button>
                      <button
                        onClick={() => void setDefaultWorkspace(workspace.workspace_id)}
                        disabled={workspace.is_default}
                      >
                        Set default
                      </button>
                      <button onClick={() => void deleteWorkspace(workspace)}>Delete</button>
                    </div>
                  </div>
                );
              })}
              {!filteredWorkspaces.length ? (
                <div className="muted" style={{ marginTop: 8 }}>
                  No workspaces yet.
                </div>
              ) : null}
            </div>
            {workspaceActionError ? (
              <div className="muted" style={{ marginTop: 6 }}>
                {workspaceActionError}
              </div>
            ) : null}
          </div>
          <div className="sidebar-section">
            <button
              className="sidebar-section-header"
              onClick={() => toggleSidebarSection("workbench")}
            >
              <span>Workbench</span>
              <span className={`chevron ${sidebarSectionsOpen.workbench ? "open" : ""}`}>
                &gt;
              </span>
            </button>
            {sidebarSectionsOpen.workbench ? (
              <div className="sidebar-section-body">
                <button
                  className={`sidebar-link ${activeSection === "Workbench" ? "active" : ""}`}
                  onClick={() => setActiveSection("Workbench")}
                >
                  Open Workbench
                </button>
              </div>
            ) : null}
          </div>
          <div className="sidebar-section">
            <button
              className="sidebar-section-header"
              onClick={() => toggleSidebarSection("tabs")}
            >
              <span>Tabs</span>
              <span className={`chevron ${sidebarSectionsOpen.tabs ? "open" : ""}`}>
                &gt;
              </span>
            </button>
            {sidebarSectionsOpen.tabs ? (
              <div className="sidebar-section-body">
                <button
                  className="sidebar-link"
                  onClick={(event) => void createWorkbenchTab(event.shiftKey)}
                  disabled={!activeWorkspaceId}
                >
                  New tab
                </button>
                <div className="tab-list">
                  {sortedWorkbenchTabs.map((tab) => {
                    const hasPane = openWorkbenchPanes.some((pane) => pane.tab_id === tab.tab_id);
                    const tabPaneStates = workbenchPanes
                      .filter((pane) => pane.tab_id === tab.tab_id)
                      .map(
                        (pane) =>
                          paneLifecycleStateById.get(pane.pane_id) ||
                          paneLifecycleStateById.get(pane.tab_id) ||
                          "open"
                      );
                    const hiddenState =
                      hasPane || !tabPaneStates.length
                        ? null
                        : (tabPaneStates[0] as "minimized" | "closed");
                    const isMinimized = hiddenState === "minimized";
                    const isClosed = hiddenState === "closed";
                    const isTabEditing = tabTitleEdit?.tab_id === tab.tab_id;
                    return (
                      <div
                        key={tab.tab_id}
                        className={`tab-row ${activeTabId === tab.tab_id ? "active" : ""} ${isMinimized ? "minimized" : ""} ${isClosed ? "closed" : ""} ${tabDropTargetId === tab.tab_id ? "drop-target" : ""} ${isTabEditing ? "editing" : ""
                          }`}
                        draggable={!isTabEditing}
                        onDragStart={(event) => !isTabEditing && handleTabDragStart(tab.tab_id, event)}
                        onDragOver={(event) => handleTabDragOver(tab.tab_id, event)}
                        onDrop={(event) => void handleTabDrop(tab.tab_id, event)}
                        onDragEnd={handleTabDragEnd}
                        onClick={() => !isTabEditing && void activateTabFromSidebar(tab.tab_id)}
                      >
                        <span
                          className="tab-color"
                          style={{ background: tab.color || "#94a3b8" }}
                        />
                        {isTabEditing ? (
                          <input
                            ref={tabTitleEditInputRef}
                            className="tab-title-input"
                            value={tabTitleEdit?.value ?? ""}
                            onChange={(e) => updateTabTitleEditValue(e.target.value)}
                            onKeyDown={(e) => {
                              if (e.key === "Enter") {
                                e.preventDefault();
                                void commitTabTitleEdit();
                              } else if (e.key === "Escape") {
                                e.preventDefault();
                                clearTabTitleEdit();
                              }
                            }}
                            onBlur={() => void commitTabTitleEdit()}
                            onClick={(e) => e.stopPropagation()}
                            spellCheck={false}
                            aria-label="Edit URL"
                            placeholder="https://example.com"
                          />
                        ) : (
                          <span
                            className="tab-title"
                            onDoubleClick={(e) => {
                              e.stopPropagation();
                              beginTabTitleEdit(tab);
                            }}
                          >
                            {tab.title_last || "Untitled tab"}
                          </span>
                        )}
                        {hiddenState ? (
                          <span
                            className={`status-dot ${hiddenState}`}
                            title={hiddenState === "minimized" ? "Minimized" : "Closed"}
                          />
                        ) : null}
                        <button
                          className="tab-close"
                          onClick={(event) => {
                            event.stopPropagation();
                            void deleteTab(tab.tab_id);
                          }}
                        >
                          x
                        </button>
                      </div>
                    );
                  })}
                  {!sortedWorkbenchTabs.length ? (
                    <div className="muted" style={{ marginTop: 6 }}>
                      No tabs yet.
                    </div>
                  ) : null}
                </div>
              </div>
            ) : null}
          </div>
          <div className="sidebar-section">
            <button
              className="sidebar-section-header"
              onClick={() => toggleSidebarSection("timeline")}
            >
              <span>Snapshots / Timeline</span>
              <span className={`chevron ${sidebarSectionsOpen.timeline ? "open" : ""}`}>
                &gt;
              </span>
            </button>
            {sidebarSectionsOpen.timeline ? (
              <div className="sidebar-section-body">
                <button
                  className={`sidebar-link ${activeSection === "Timeline" ? "active" : ""}`}
                  onClick={() => setActiveSection("Timeline")}
                >
                  Open timeline
                </button>
                {snapshotLastId ? (
                  <div className="muted sidebar-meta">
                    Last snapshot: {shortText(snapshotLastId, 12)}
                  </div>
                ) : null}
              </div>
            ) : null}
          </div>
          <div className="sidebar-section">
            <button
              className="sidebar-section-header"
              onClick={() => toggleSidebarSection("templates")}
            >
              <span>Templates</span>
              <span className={`chevron ${sidebarSectionsOpen.templates ? "open" : ""}`}>
                &gt;
              </span>
            </button>
            {sidebarSectionsOpen.templates ? (
              <div className="sidebar-section-body">
                <button
                  className={`sidebar-link ${activeSection === "Templates" ? "active" : ""}`}
                  onClick={() => setActiveSection("Templates")}
                >
                  Open templates
                </button>
              </div>
            ) : null}
          </div>
          {effectiveDeveloperMode ? (
            <div className="sidebar-section">
              <button className="sidebar-section-header" onClick={() => setActiveSection("Workspace")}>
                <span>Workspace Data</span>
                <span className="chevron open">&gt;</span>
              </button>
              <div className="sidebar-section-body">
                <button
                  className={`sidebar-link ${activeSection === "Workspace" ? "active" : ""}`}
                  onClick={() => setActiveSection("Workspace")}
                >
                  Open workspace data
                </button>
              </div>
            </div>
          ) : null}
          <div className="sidebar-footer">
            <div className="section-title">Settings</div>
            {settingsTabs.map((section) => (
              <button
                key={section}
                className={`sidebar-link ${activeSection === "Settings" && settingsSection === section
                  ? "active"
                  : ""
                  }`}
                onClick={() => {
                  setActiveSection("Settings");
                  setSettingsSection(section);
                }}
              >
                {settingsLabels[section]}
              </button>
            ))}
          </div>
        </aside>
        <div className="main">
          <div className={contentClassName}>{tabContent}</div>
        </div>
      </div>
      <button
        className="command-dock-fab"
        title="Open Command Dock (Ctrl/Cmd+K)"
        onClick={() => {
          setDockOpen(true);
          setDockNotice("");
        }}
      >
        SD
      </button>
      {dockOpen ? (
        <div
          className="command-dock-overlay"
          onMouseDown={() => {
            closeDockPanel();
          }}
        >
          <div
            className="command-dock"
            onMouseDown={(event) => event.stopPropagation()}
          >
            <div className="command-dock-title">Command Dock</div>
            <input
              ref={dockInputRef}
              className="command-dock-input"
              value={dockQuery}
              onChange={(event) => {
                setDockQuery(event.target.value);
                setDockActiveIndex(0);
              }}
              onKeyDown={(event) => {
                if (event.key === "Enter") {
                  event.preventDefault();
                  void submitDockQuery();
                }
              }}
              placeholder="Type command, URL, or search query"
              spellCheck={false}
            />
            <div className="command-dock-list">
              {rankedDockCommands.length ? (
                rankedDockCommands.slice(0, 8).map((command, index) => (
                  <button
                    key={command.id}
                    className={`command-dock-item ${index === dockActiveIndex ? "active" : ""}`}
                    onMouseEnter={() => setDockActiveIndex(index)}
                    onClick={() => {
                      void runDockCommand(command);
                    }}
                  >
                    <span>{command.label}</span>
                  </button>
                ))
              ) : (
                <div className="muted">
                  Press Enter to open URL or search using your configured template.
                </div>
              )}
            </div>
            <div className="command-dock-footer muted">
              <span>Mode: {linkOpenMode === "here" ? "Open Here" : "Open Child Pane"}</span>
              <span> · </span>
              <span>Search cap: {maxQueryChars}</span>
            </div>
            {dockNotice ? <div className="command-dock-notice">{dockNotice}</div> : null}
          </div>
        </div>
      ) : null}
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
      {shareSensitivePromptOpen ? (
        <div className="modal-backdrop">
          <div className="modal">
            <div className="modal-title">Include sensitive data?</div>
            <div className="muted" style={{ marginTop: 6 }}>
              You are about to include URLs, scroll, screenshots, or MHTML in a template.
              Share only with trusted recipients.
            </div>
            <label className="checkbox" style={{ marginTop: 12 }}>
              <input
                type="checkbox"
                checked={shareSensitivePromptDontAsk}
                onChange={(e) => setShareSensitivePromptDontAsk(e.target.checked)}
              />
              <span>Don&apos;t ask again</span>
            </label>
            <div className="modal-actions">
              <button onClick={() => void confirmShareSensitivePrompt(false)}>Cancel</button>
              <button onClick={() => void confirmShareSensitivePrompt(true)}>
                Enable
              </button>
            </div>
          </div>
        </div>
      ) : null}
    </div>
  );
}
