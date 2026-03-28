export type WorkbenchWorkspace = {
  workspace_id: string;
  name: string;
  created_at_ms: number;
  updated_at_ms: number;
  last_opened_at_ms: number;
  is_default: boolean;
  layout_version?: string | null;
  ui_prefs?: Record<string, any> | null;
};

export type WorkbenchTab = {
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

export type WorkbenchPane = {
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

export type DesktopEdge = {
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

export type EnvironmentRow = {
  env_id: string;
  name: string;
  is_default: boolean;
  metadata?: Record<string, any> | null;
  created_at_ms: number;
  updated_at_ms: number;
};

export type PaneEnvironmentBinding = {
  pane_id: string;
  env_id: string;
  created_at_ms: number;
  updated_at_ms: number;
};

export type EnvStateResponse = {
  ok: boolean;
  default_env_id?: string | null;
  environments?: EnvironmentRow[];
  pane_env_bindings?: PaneEnvironmentBinding[];
};

export type DesktopNode = {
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

export type VNextStateResponse = {
  ok: boolean;
  contract_version?: string;
  workspace_id?: string;
  workspaces?: WorkbenchWorkspace[];
  nodes?: DesktopNode[];
  edges?: DesktopEdge[];
};

export type LivePaneState = {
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

export type LiveStateResponse = {
  ok: boolean;
  state?: LivePaneState;
  states?: LivePaneState[];
};

export function workbenchTabFromDesktopNode(node: DesktopNode, position: number): WorkbenchTab {
  return {
    tab_id: node.source_tab_id || node.node_id,
    workspace_id: node.workspace_id,
    title_last: node.title ?? "",
    url_last: node.url ?? "",
    color: node.color ?? "",
    resume_state: node.resume_state ?? "unloaded",
    last_scroll: node.last_scroll ?? null,
    offline_artifacts: node.offline_artifacts ?? null,
    position,
  };
}

export function workbenchPaneFromDesktopNode(node: DesktopNode): WorkbenchPane {
  return {
    pane_id: node.node_id,
    workspace_id: node.workspace_id,
    tab_id: node.source_tab_id || node.node_id,
    note: node.note ?? null,
    x: node.x,
    y: node.y,
    w: node.w,
    h: node.h,
    z_index: node.z_index,
    is_focused: node.is_focused,
  };
}

export function buildPaneAutoLiveDisabledFromNodes(nodes: DesktopNode[]) {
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
  return disabled;
}

export function buildWorkbenchProjection(
  workspaceId: string,
  nodes: DesktopNode[],
  workspaces: WorkbenchWorkspace[]
) {
  const paneNodes = nodes
    .filter((node) => node.workspace_id === workspaceId && node.node_type === "pane")
    .sort((a, b) => a.z_index - b.z_index || a.node_id.localeCompare(b.node_id));

  const panes = paneNodes.map((node) => workbenchPaneFromDesktopNode(node));

  const tabSourceNodes = [...paneNodes].sort((a, b) => {
    const aRank = a.state === "open" ? 0 : 1;
    const bRank = b.state === "open" ? 0 : 1;
    return aRank - bRank || a.z_index - b.z_index || a.node_id.localeCompare(b.node_id);
  });

  const tabs: WorkbenchTab[] = [];
  const seen = new Set<string>();
  for (const node of tabSourceNodes) {
    const tabId = node.source_tab_id || node.node_id;
    if (seen.has(tabId)) continue;
    seen.add(tabId);
    tabs.push(workbenchTabFromDesktopNode(node, tabs.length));
  }

  const activeWorkspace = workspaces.find((row) => row.workspace_id === workspaceId) ?? null;
  const preferredActiveTabId =
    activeWorkspace?.ui_prefs && typeof activeWorkspace.ui_prefs.active_tab_id === "string"
      ? activeWorkspace.ui_prefs.active_tab_id
      : "";
  const activeTabId = tabs.some((tab) => tab.tab_id === preferredActiveTabId)
    ? preferredActiveTabId
    : (tabs[0]?.tab_id ?? "");

  return { tabs, panes, activeTabId };
}

export function getOfflineArtifacts(tab?: WorkbenchTab | null) {
  if (!tab || !tab.offline_artifacts || typeof tab.offline_artifacts !== "object") {
    return null;
  }
  return tab.offline_artifacts as Record<string, any>;
}

export function hasOfflineMhtml(tab?: WorkbenchTab | null) {
  const artifacts = getOfflineArtifacts(tab);
  return Boolean(artifacts && typeof artifacts.mhtml_relpath === "string");
}

export function offlineAssetUrl(workspaceId: string, relpath: string) {
  const trimmed = relpath.replace(/^\/+/, "");
  return `app://offline/${workspaceId}/${trimmed}`;
}

export function offlinePreviewUrl(workspaceId: string, tab: WorkbenchTab) {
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

export function offlineUnavailableReason(tab?: WorkbenchTab | null) {
  const artifacts = getOfflineArtifacts(tab);
  if (!artifacts) return "";
  const code = typeof artifacts.last_error_code === "string" ? artifacts.last_error_code : "";
  const message =
    typeof artifacts.last_error_message === "string" ? artifacts.last_error_message : "";
  if (code && message) return `${code}: ${message}`;
  return code || message;
}
