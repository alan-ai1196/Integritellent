import { callWorldStateQuery } from "./worldContracts";
import { getRuntimeLiveState } from "./infrastructureQueryContracts";
import {
  buildPaneAutoLiveDisabledFromNodes,
  buildWorkbenchProjection,
  type DesktopEdge,
  type DesktopNode,
  type LivePaneState,
  type LiveStateResponse,
  type VNextStateResponse,
  type WorkbenchPane,
  type WorkbenchTab,
  type WorkbenchWorkspace,
} from "./workbenchShell";
import { updateWorkspaceCommand } from "./domainCommandContracts";

type SetState<T> = (value: T | ((prev: T) => T)) => void;

export async function loadWorkbenchStateWithProjection(options: {
  setWorkbenchLoading: (value: boolean) => void;
  setWorkbenchError: (message: string) => void;
  setWorkspaces: SetState<WorkbenchWorkspace[]>;
  setActiveWorkspaceId: (workspaceId: string) => void;
  setWorkbenchTabs: SetState<WorkbenchTab[]>;
  setWorkbenchPanes: SetState<WorkbenchPane[]>;
  setActiveTabId: (tabId: string) => void;
  setDesktopNodes: SetState<DesktopNode[]>;
  setDesktopEdges: SetState<DesktopEdge[]>;
  setPaneAutoLiveDisabled: SetState<Record<string, boolean>>;
  setLiveStates: SetState<Record<string, LivePaneState>>;
  normalizeLiveStates: (rows: LivePaneState[]) => Record<string, LivePaneState>;
  loadEnvState: () => Promise<void>;
  ensureWorkspaceEntryPoint: (
    workspaceId: string,
    panes: WorkbenchPane[],
    nodes: DesktopNode[]
  ) => Promise<void>;
}) {
  options.setWorkbenchLoading(true);
  options.setWorkbenchError("");
  try {
    const [graphResponse, liveResponse] = await Promise.all([
      callWorldStateQuery<VNextStateResponse>(),
      getRuntimeLiveState<LiveStateResponse>().catch(() => ({ ok: true, states: [] })),
    ]);
    if (!graphResponse.ok) {
      throw new Error("Failed to load workbench state.");
    }

    const nextWorkspaceId = graphResponse.workspace_id ?? "";
    const nextWorkspaces = graphResponse.workspaces ?? [];
    const nextNodes = graphResponse.nodes ?? [];
    const nextEdges = graphResponse.edges ?? [];
    const projection = buildWorkbenchProjection(nextWorkspaceId, nextNodes, nextWorkspaces);

    options.setWorkspaces(nextWorkspaces);
    options.setActiveWorkspaceId(nextWorkspaceId);
    options.setWorkbenchTabs(projection.tabs);
    options.setWorkbenchPanes(projection.panes);
    options.setActiveTabId(projection.activeTabId);
    options.setDesktopNodes(nextNodes);
    options.setDesktopEdges(nextEdges);
    options.setPaneAutoLiveDisabled(buildPaneAutoLiveDisabledFromNodes(nextNodes));

    const liveStateRows = Array.isArray(liveResponse.states)
      ? liveResponse.states
      : "state" in liveResponse && liveResponse.state
        ? [liveResponse.state]
        : [];
    options.setLiveStates(options.normalizeLiveStates(liveStateRows));
    await options.loadEnvState();
    await options.ensureWorkspaceEntryPoint(nextWorkspaceId, projection.panes, nextNodes);
  } catch (error) {
    options.setWorkbenchError((error as Error).message);
  } finally {
    options.setWorkbenchLoading(false);
  }
}

export async function markWorkspaceAutoBootstrapWithProjection(options: {
  workspaceId: string;
  workspaces: WorkbenchWorkspace[];
  setWorkspaces: SetState<WorkbenchWorkspace[]>;
}) {
  const { workspaceId, workspaces, setWorkspaces } = options;
  if (!workspaceId) return;
  const workspace = workspaces.find((row) => row.workspace_id === workspaceId) ?? null;
  const basePrefs =
    workspace?.ui_prefs && typeof workspace.ui_prefs === "object" ? workspace.ui_prefs : {};
  const nextPrefs = {
    ...basePrefs,
    auto_newtab_bootstrap_at_ms: Date.now(),
  };
  setWorkspaces((prev) =>
    prev.map((row) => (row.workspace_id === workspaceId ? { ...row, ui_prefs: nextPrefs } : row))
  );
  try {
    await updateWorkspaceCommand({
      workspace_id: workspaceId,
      ui_prefs: nextPrefs,
    });
  } catch {
    // Best effort marker for auditability; do not block bootstrap flow.
  }
}

export async function ensureWorkspaceEntryPointWithProjection(options: {
  workspaceId: string;
  panes: WorkbenchPane[];
  nodes: DesktopNode[];
  emptyWorkspaceBootstrapInFlightRef: { current: Set<string> };
  centeredPaneWorldPosition: () => { x: number; y: number };
  createNodeBackedPaneForTab: (input: {
    workspaceId: string;
    tabId: string;
    title: string;
    url: string;
    color: string;
    resumeState: string;
    x: number;
    y: number;
    w: number;
    h: number;
    isFocused: boolean;
    position: number;
  }) => Promise<{ pane: WorkbenchPane }>;
  generateClientTabId: () => string;
  pickTabColor: () => string;
  defaultNewTabUrl: string;
  defaultPaneWidth: number;
  defaultPaneHeight: number;
  bindPaneToEnvironment: (paneId: string, envId: string) => Promise<void>;
  effectiveDefaultEnvId: () => string;
  markWorkspaceAutoBootstrap: (workspaceId: string) => Promise<void>;
  setDockNotice: (message: string) => void;
  loadWorkbenchState: () => Promise<void>;
  setWorkspaceActionError: (message: string) => void;
}) {
  const {
    workspaceId,
    panes,
    nodes,
    emptyWorkspaceBootstrapInFlightRef,
    centeredPaneWorldPosition,
    createNodeBackedPaneForTab,
    generateClientTabId,
    pickTabColor,
    defaultNewTabUrl,
    defaultPaneWidth,
    defaultPaneHeight,
    bindPaneToEnvironment,
    effectiveDefaultEnvId,
    markWorkspaceAutoBootstrap,
    setDockNotice,
    loadWorkbenchState,
    setWorkspaceActionError,
  } = options;
  if (!workspaceId) return;
  const hasInteractivePanes = panes.some((pane) => pane.workspace_id === workspaceId);
  const hasInteractiveNodes = nodes.some(
    (node) =>
      node.workspace_id === workspaceId &&
      (node.node_type === "pane" || node.node_type === "folder")
  );
  if (hasInteractivePanes || hasInteractiveNodes) {
    return;
  }
  if (emptyWorkspaceBootstrapInFlightRef.current.has(workspaceId)) {
    return;
  }
  emptyWorkspaceBootstrapInFlightRef.current.add(workspaceId);
  try {
    const centered = centeredPaneWorldPosition();
    const { pane } = await createNodeBackedPaneForTab({
      workspaceId,
      tabId: generateClientTabId(),
      title: "New Pane",
      url: defaultNewTabUrl,
      color: pickTabColor(),
      resumeState: "unloaded",
      x: centered.x,
      y: centered.y,
      w: defaultPaneWidth,
      h: defaultPaneHeight,
      isFocused: true,
      position: 0,
    });
    await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());
    await markWorkspaceAutoBootstrap(workspaceId);
    setDockNotice("Workspace was empty. Added a New Pane entry point.");
    await loadWorkbenchState();
  } catch (error) {
    setWorkspaceActionError((error as Error).message);
  } finally {
    emptyWorkspaceBootstrapInFlightRef.current.delete(workspaceId);
  }
}
