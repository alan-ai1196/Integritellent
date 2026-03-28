import {
  createWorldPaneNode,
  createWorldReferenceEdge,
  updateWorldEdge,
  updateWorldNode,
} from "./worldActionContracts";
import type { DesktopEdge, DesktopNode, WorkbenchPane, WorkbenchTab } from "./workbenchShell";

type SetWorkspaceActionError = (message: string) => void;

export async function updateDesktopEdgeAction(options: {
  edgeId: string;
  patch: Partial<DesktopEdge>;
  desktopEdges: DesktopEdge[];
  mergeDesktopEdge: (edge: DesktopEdge) => void;
}) {
  const { edgeId, patch, desktopEdges, mergeDesktopEdge } = options;
  const existing = desktopEdges.find((edge) => edge.edge_id === edgeId);
  if (!existing) return;
  const action: Record<string, any> = {};
  if (patch.label !== undefined) action.label = patch.label;
  if (patch.source_url !== undefined) action.source_url = patch.source_url;
  if (patch.source_anchor_text !== undefined) action.source_anchor_text = patch.source_anchor_text;
  if (patch.weakened !== undefined) action.weakened = patch.weakened;
  if (patch.broken !== undefined) action.broken = patch.broken;
  try {
    const result = await updateWorldEdge<{ edge?: DesktopEdge }>(edgeId, action);
    if (result.edge) {
      mergeDesktopEdge(result.edge);
    } else {
      mergeDesktopEdge({
        ...existing,
        ...patch,
        updated_at_ms: Date.now(),
      });
    }
  } catch {
    mergeDesktopEdge({
      ...existing,
      ...patch,
      updated_at_ms: Date.now(),
    });
  }
}

export async function markNodeEdgesBrokenAction(options: {
  nodeId: string;
  desktopEdges: DesktopEdge[];
  updateDesktopEdge: (edgeId: string, patch: Partial<DesktopEdge>) => Promise<void>;
}) {
  const { nodeId, desktopEdges, updateDesktopEdge } = options;
  if (!nodeId) return;
  const related = desktopEdges.filter(
    (edge) => !edge.broken && (edge.from_node_id === nodeId || edge.to_node_id === nodeId)
  );
  for (const edge of related) {
    await updateDesktopEdge(edge.edge_id, { broken: true });
  }
}

export async function reconcileEdgeDriftForTabAction(options: {
  tabId: string;
  currentUrl: string;
  desktopEdges: DesktopEdge[];
  desktopNodes: DesktopNode[];
  normalizeUrlInput: (raw: string) => string;
  updateDesktopEdge: (edgeId: string, patch: Partial<DesktopEdge>) => Promise<void>;
}) {
  const { tabId, currentUrl, desktopEdges, desktopNodes, normalizeUrlInput, updateDesktopEdge } =
    options;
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

export async function ensureDesktopNodeForPaneAction(options: {
  pane: WorkbenchPane;
  tab: WorkbenchTab | null;
  activeWorkspaceId: string;
  findDesktopNodeForPane: (pane: WorkbenchPane) => DesktopNode | null;
  mergeDesktopNode: (node: DesktopNode) => void;
}) {
  const { pane, tab, activeWorkspaceId, findDesktopNodeForPane, mergeDesktopNode } = options;
  const existing = findDesktopNodeForPane(pane);
  if (existing) return existing;
  if (!activeWorkspaceId) return null;

  const action: Record<string, any> = {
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
  const result = await createWorldPaneNode<{ node?: DesktopNode }>(action);
  if (!result.node) return null;
  mergeDesktopNode(result.node);
  return result.node;
}

export async function setPaneLifecycleStateAction(options: {
  pane: WorkbenchPane;
  nextState: "open" | "minimized" | "closed";
  workbenchTabs: WorkbenchTab[];
  ensureDesktopNodeForPane: (pane: WorkbenchPane, tab: WorkbenchTab | null) => Promise<DesktopNode | null>;
  mergeDesktopNode: (node: DesktopNode) => void;
}) {
  const { pane, nextState, workbenchTabs, ensureDesktopNodeForPane, mergeDesktopNode } = options;
  const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) ?? null;
  const node = await ensureDesktopNodeForPane(pane, tab);
  if (!node) return;
  const result = await updateWorldNode<{ node?: DesktopNode }>(node.node_id, {
    state: nextState,
    x: pane.x,
    y: pane.y,
    w: pane.w,
    h: pane.h,
    z_index: pane.z_index,
    is_focused: pane.is_focused,
  });
  if (result.node) {
    mergeDesktopNode(result.node);
  }
}

export async function persistPaneLayoutAction(options: {
  pane: WorkbenchPane;
  updateDesktopNode: (nodeId: string, patch: Record<string, any>) => Promise<DesktopNode>;
  syncLiveBounds: (paneId: string) => Promise<void>;
  setWorkspaceActionError: SetWorkspaceActionError;
}) {
  const { pane, updateDesktopNode, syncLiveBounds, setWorkspaceActionError } = options;
  try {
    await updateDesktopNode(pane.pane_id, {
      x: pane.x,
      y: pane.y,
      w: pane.w,
      h: pane.h,
    });
    await syncLiveBounds(pane.pane_id);
  } catch (error) {
    setWorkspaceActionError((error as Error).message);
  }
}

export async function createDesktopReferenceEdgeAction(options: {
  activeWorkspaceId: string;
  openerPane: WorkbenchPane;
  childPane: WorkbenchPane;
  sourceUrl: string;
  anchorText: string;
  workbenchTabs: WorkbenchTab[];
  ensureDesktopNodeForPane: (pane: WorkbenchPane, tab: WorkbenchTab | null) => Promise<DesktopNode | null>;
  mergeDesktopEdge: (edge: DesktopEdge) => void;
  setWorkspaceActionError: SetWorkspaceActionError;
}) {
  const {
    activeWorkspaceId,
    openerPane,
    childPane,
    sourceUrl,
    anchorText,
    workbenchTabs,
    ensureDesktopNodeForPane,
    mergeDesktopEdge,
    setWorkspaceActionError,
  } = options;
  if (!activeWorkspaceId) return;
  const openerTab = workbenchTabs.find((row) => row.tab_id === openerPane.tab_id) ?? null;
  const childTab = workbenchTabs.find((row) => row.tab_id === childPane.tab_id) ?? null;
  const fromNode = await ensureDesktopNodeForPane(openerPane, openerTab);
  const toNode = await ensureDesktopNodeForPane(childPane, childTab);
  if (!fromNode || !toNode) return;

  const label = (anchorText || sourceUrl).trim();
  try {
    const result = await createWorldReferenceEdge<{ edge?: DesktopEdge }>({
      workspace_id: activeWorkspaceId,
      from_node_id: fromNode.node_id,
      to_node_id: toNode.node_id,
      relation_type: "reference",
      label,
      source_url: sourceUrl,
      source_anchor_text: anchorText || null,
      weakened: false,
      broken: false,
    });
    if (result.edge) {
      mergeDesktopEdge(result.edge);
    }
  } catch (error) {
    setWorkspaceActionError((error as Error).message);
  }
}
