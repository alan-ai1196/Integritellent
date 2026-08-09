import React from "react";

import { createWorkspaceCommand, switchWorkspaceCommand } from "./domainCommandContracts";
import type { WorkbenchPane, WorkbenchTab, WorkbenchWorkspace } from "./workbenchShell";
import { initialPaneTitle } from "../routing/paneUrl";

type SetState<T> = React.Dispatch<React.SetStateAction<T>>;

type UseWorkbenchTabCreationActionsOptions = {
  activeWorkspaceId: string;
  workspaces: WorkbenchWorkspace[];
  workbenchTabs: WorkbenchTab[];
  workbenchPanes: WorkbenchPane[];
  setWorkbenchTabs: SetState<WorkbenchTab[]>;
  setWorkbenchPanes: SetState<WorkbenchPane[]>;
  setPaneAutoLiveDisabled: SetState<Record<string, boolean>>;
  setWorkspaceActionError: (message: string) => void;
  setActiveSection: (section: "Workbench" | "Home" | "Workspace" | "Timeline" | "Templates" | "Settings") => void;
  bindPaneToEnvironment: (paneId: string, envId: string) => Promise<void>;
  effectiveDefaultEnvId: () => string;
  selectTab: (tabId: string, opts?: { skipCache?: boolean }) => Promise<void>;
  focusPane: (paneId: string) => Promise<void>;
  ensureLiveForPane: (pane: WorkbenchPane, opts?: { url?: string }) => Promise<void>;
  loadWorkbenchState: () => Promise<void>;
  createNodeBackedPaneForTab: (options: {
    workspaceId: string;
    tabId: string;
    title: string;
    url: string;
    color: string;
    resumeState: string;
    note?: string | null;
    x: number;
    y: number;
    w: number;
    h: number;
    isFocused: boolean;
    position: number;
    lastScroll?: Record<string, any> | null;
    offlineArtifacts?: Record<string, any> | null;
    quickResumeEnabled?: boolean;
  }) => Promise<{ tab: WorkbenchTab; pane: WorkbenchPane }>;
  generateClientTabId: () => string;
  pickTabColor: () => string;
  centeredPaneWorldPosition: () => { x: number; y: number };
  canvasRef: React.RefObject<HTMLDivElement | null>;
  desktopCameraRef: React.MutableRefObject<{ x: number; y: number; zoom: number }>;
  defaultNewTabUrl: string;
  defaultPaneWidth: number;
  defaultPaneHeight: number;
  popupPaneCascadeOffset: number;
  commitAddressForPane: (paneId: string, rawValue: string) => Promise<void>;
  isWebTargetUrl: (raw: string) => boolean;
};

export function useWorkbenchTabCreationActions({
  activeWorkspaceId,
  workspaces,
  workbenchTabs,
  workbenchPanes,
  setWorkbenchTabs,
  setWorkbenchPanes,
  setPaneAutoLiveDisabled,
  setWorkspaceActionError,
  setActiveSection,
  bindPaneToEnvironment,
  effectiveDefaultEnvId,
  selectTab,
  focusPane,
  ensureLiveForPane,
  loadWorkbenchState,
  createNodeBackedPaneForTab,
  generateClientTabId,
  pickTabColor,
  centeredPaneWorldPosition,
  canvasRef,
  desktopCameraRef,
  defaultNewTabUrl,
  defaultPaneWidth,
  defaultPaneHeight,
  popupPaneCascadeOffset,
  commitAddressForPane,
  isWebTargetUrl,
}: UseWorkbenchTabCreationActionsOptions) {
  const createTabFromPopup = React.useCallback(
    async (url: string, openerPaneId?: string): Promise<{ tab: WorkbenchTab; pane: WorkbenchPane } | null> => {
      if (!activeWorkspaceId) {
        try {
          const response = await createWorkspaceCommand<{ workspace: WorkbenchWorkspace }>({
            name: "New workspace",
            set_default: workspaces.length === 0,
          });
          await switchWorkspaceCommand(response.workspace.workspace_id);
          await loadWorkbenchState();
          return null;
        } catch (error) {
          setWorkspaceActionError((error as Error).message);
          return null;
        }
      }

      setWorkspaceActionError("");
      try {
        const isWebTarget = isWebTargetUrl(url);
        const tabId = generateClientTabId();

        let x = desktopCameraRef.current.x + 40;
        let y = desktopCameraRef.current.y + 40;
        const openerPane = openerPaneId
          ? workbenchPanes.find((pane) => pane.pane_id === openerPaneId) ?? null
          : null;
        if (openerPane && canvasRef.current) {
          const bounds = canvasRef.current.getBoundingClientRect();
          const zoom = Math.max(0.0001, desktopCameraRef.current.zoom || 1);
          const maxX =
            desktopCameraRef.current.x +
            Math.max(0, (bounds.width - defaultPaneWidth - 20) / zoom);
          const maxY =
            desktopCameraRef.current.y +
            Math.max(0, (bounds.height - defaultPaneHeight - 20) / zoom);
          x = Math.min(openerPane.x + popupPaneCascadeOffset, maxX);
          y = Math.min(openerPane.y + popupPaneCascadeOffset, maxY);
          x = Math.max(desktopCameraRef.current.x, x);
          y = Math.max(desktopCameraRef.current.y, y);
        } else if (canvasRef.current) {
          const centered = centeredPaneWorldPosition();
          x = centered.x;
          y = centered.y;
        }

        const { tab, pane } = await createNodeBackedPaneForTab({
          workspaceId: activeWorkspaceId,
          tabId,
          title: initialPaneTitle(url),
          url,
          color: pickTabColor(),
          resumeState: isWebTarget ? "live_loading" : "unloaded",
          x,
          y,
          w: defaultPaneWidth,
          h: defaultPaneHeight,
          isFocused: true,
          position: workbenchTabs.length,
        });
        setWorkbenchTabs((prev) => [...prev, tab]);
        setWorkbenchPanes((prev) => [...prev, pane]);
        setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
        await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());
        await selectTab(tab.tab_id, { skipCache: true });
        await focusPane(pane.pane_id);
        await ensureLiveForPane(pane, { url });
        return { tab, pane };
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
        return null;
      }
    },
    [
      activeWorkspaceId,
      bindPaneToEnvironment,
      canvasRef,
      createNodeBackedPaneForTab,
      defaultPaneHeight,
      defaultPaneWidth,
      desktopCameraRef,
      effectiveDefaultEnvId,
      ensureLiveForPane,
      focusPane,
      generateClientTabId,
      isWebTargetUrl,
      loadWorkbenchState,
      pickTabColor,
      popupPaneCascadeOffset,
      selectTab,
      setPaneAutoLiveDisabled,
      setWorkbenchPanes,
      setWorkbenchTabs,
      setWorkspaceActionError,
      workbenchPanes,
      workspaces.length,
      centeredPaneWorldPosition,
    ]
  );

  const openPopupInCurrentPane = React.useCallback(
    async (url: string, openerPaneId: string) => {
      const openerPane =
        workbenchPanes.find((pane) => pane.pane_id === openerPaneId) ?? null;
      if (!openerPane) {
        await createTabFromPopup(url);
        return;
      }
      await focusPane(openerPane.pane_id);
      await commitAddressForPane(openerPane.pane_id, url);
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [openerPane.pane_id]: false }));
      setActiveSection("Workbench");
    },
    [
      commitAddressForPane,
      createTabFromPopup,
      focusPane,
      setActiveSection,
      setPaneAutoLiveDisabled,
      workbenchPanes,
    ]
  );

  const createWorkbenchTab = React.useCallback(
    async (forceEnvPicker = false) => {
      if (!activeWorkspaceId) {
        setWorkspaceActionError("Create a workspace first.");
        return;
      }
      if (forceEnvPicker) {
        const target = encodeURIComponent(defaultNewTabUrl);
        await createTabFromPopup(`app://env/select?target=${target}`);
        return;
      }
      setWorkspaceActionError("");
      try {
        const centered = centeredPaneWorldPosition();
        const tabId = generateClientTabId();
        const { tab, pane } = await createNodeBackedPaneForTab({
          workspaceId: activeWorkspaceId,
          tabId,
          title: "New Pane",
          url: defaultNewTabUrl,
          color: pickTabColor(),
          resumeState: "unloaded",
          x: centered.x,
          y: centered.y,
          w: defaultPaneWidth,
          h: defaultPaneHeight,
          isFocused: true,
          position: workbenchTabs.length,
        });
        setWorkbenchTabs((prev) => [...prev, tab]);
        setWorkbenchPanes((prev) => [...prev, pane]);
        setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
        await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());
        await selectTab(tab.tab_id, { skipCache: true });
        await focusPane(pane.pane_id);
        await ensureLiveForPane(pane, { url: tab.url_last });
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [
      activeWorkspaceId,
      bindPaneToEnvironment,
      createNodeBackedPaneForTab,
      createTabFromPopup,
      defaultNewTabUrl,
      defaultPaneHeight,
      defaultPaneWidth,
      effectiveDefaultEnvId,
      ensureLiveForPane,
      focusPane,
      generateClientTabId,
      pickTabColor,
      selectTab,
      setPaneAutoLiveDisabled,
      setWorkbenchPanes,
      setWorkbenchTabs,
      setWorkspaceActionError,
      workbenchTabs.length,
      centeredPaneWorldPosition,
    ]
  );

  const createPaneForTab = React.useCallback(
    async (tabId: string, x: number, y: number) => {
      if (!activeWorkspaceId || !tabId) return null;
      try {
        const tab = workbenchTabs.find((row) => row.tab_id === tabId) ?? null;
        const { pane } = await createNodeBackedPaneForTab({
          workspaceId: activeWorkspaceId,
          tabId,
          title: tab?.title_last || "New Pane",
          url: tab?.url_last || defaultNewTabUrl,
          color: tab?.color || pickTabColor(),
          resumeState: tab?.resume_state || "unloaded",
          lastScroll: tab?.last_scroll || null,
          offlineArtifacts: tab?.offline_artifacts || null,
          x,
          y,
          w: defaultPaneWidth,
          h: defaultPaneHeight,
          isFocused: true,
          position: tab?.position ?? 0,
        });
        setWorkbenchPanes((prev) => [...prev, pane]);
        setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
        await bindPaneToEnvironment(pane.pane_id, effectiveDefaultEnvId());
        await focusPane(pane.pane_id);
        await ensureLiveForPane(pane, { url: tab?.url_last });
        return pane;
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
        return null;
      }
    },
    [
      activeWorkspaceId,
      bindPaneToEnvironment,
      createNodeBackedPaneForTab,
      defaultNewTabUrl,
      defaultPaneHeight,
      defaultPaneWidth,
      effectiveDefaultEnvId,
      ensureLiveForPane,
      focusPane,
      pickTabColor,
      setPaneAutoLiveDisabled,
      setWorkbenchPanes,
      setWorkspaceActionError,
      workbenchTabs,
    ]
  );

  return {
    openPopupInCurrentPane,
    createTabFromPopup,
    createWorkbenchTab,
    createPaneForTab,
  };
}
