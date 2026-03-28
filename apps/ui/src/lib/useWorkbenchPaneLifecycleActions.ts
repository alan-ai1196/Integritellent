import React from "react";

import { setRuntimePaneBounds } from "./liveRuntimeContracts";
import { updateWorldNode } from "./worldActionContracts";
import type { DesktopNode, LivePaneState, WorkbenchPane, WorkbenchTab } from "./workbenchShell";

type SetState<T> = React.Dispatch<React.SetStateAction<T>>;

type UseWorkbenchPaneLifecycleActionsOptions = {
  workbenchTabs: WorkbenchTab[];
  liveStatesRef: React.MutableRefObject<Record<string, LivePaneState>>;
  canvasRef: React.RefObject<HTMLDivElement | null>;
  desktopCameraRef: React.MutableRefObject<{ x: number; y: number; zoom: number }>;
  maximizedPanes: Record<string, { x: number; y: number; w: number; h: number }>;
  setPaneIconMenu: (value: { paneId: string; state: "minimized" | "closed"; x: number; y: number } | null) => void;
  setPaneAutoLiveDisabled: SetState<Record<string, boolean>>;
  setPanePreviewModes: SetState<Record<string, "screenshot" | "offline">>;
  setMaximizedPanes: SetState<Record<string, { x: number; y: number; w: number; h: number }>>;
  setWorkbenchPanes: SetState<WorkbenchPane[]>;
  ensureDesktopNodeForPane: (pane: WorkbenchPane, tab: WorkbenchTab | null) => Promise<DesktopNode | null>;
  mergeDesktopNode: (node: DesktopNode) => void;
  setPaneLifecycleState: (pane: WorkbenchPane, nextState: "open" | "minimized" | "closed") => Promise<void>;
  focusPane: (paneId: string) => Promise<void>;
  queueLiveBoundsSync: (paneId: string) => void;
  attachLive: (pane: WorkbenchPane) => Promise<void>;
  detachLive: (paneId: string, opts?: { skipCache?: boolean }) => Promise<void>;
  runLiveCommand: <T extends Record<string, any>>(promise: Promise<T>, opts?: { silent?: boolean }) => Promise<T | null>;
  persistPaneLayout: (pane: WorkbenchPane) => Promise<void>;
};

export function useWorkbenchPaneLifecycleActions({
  workbenchTabs,
  liveStatesRef,
  canvasRef,
  desktopCameraRef,
  maximizedPanes,
  setPaneIconMenu,
  setPaneAutoLiveDisabled,
  setPanePreviewModes,
  setMaximizedPanes,
  setWorkbenchPanes,
  ensureDesktopNodeForPane,
  mergeDesktopNode,
  setPaneLifecycleState,
  focusPane,
  queueLiveBoundsSync,
  attachLive,
  detachLive,
  runLiveCommand,
  persistPaneLayout,
}: UseWorkbenchPaneLifecycleActionsOptions) {
  const setPaneQuickResumeEnabled = React.useCallback(
    async (pane: WorkbenchPane, enabled: boolean) => {
      const tab = workbenchTabs.find((row) => row.tab_id === pane.tab_id) ?? null;
      const node = await ensureDesktopNodeForPane(pane, tab);
      if (!node) return;
      const result = await updateWorldNode<{ node?: DesktopNode }>(node.node_id, {
        quick_resume_enabled: enabled,
      });
      if (result.node) {
        mergeDesktopNode(result.node);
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
    },
    [
      detachLive,
      ensureDesktopNodeForPane,
      liveStatesRef,
      mergeDesktopNode,
      setPaneAutoLiveDisabled,
      setPanePreviewModes,
      workbenchTabs,
    ]
  );

  const restorePaneFromIcon = React.useCallback(
    async (pane: WorkbenchPane, state: "minimized" | "closed", openHere = false) => {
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
    },
    [attachLive, focusPane, queueLiveBoundsSync, setPaneAutoLiveDisabled, setPaneIconMenu, setPaneLifecycleState, setPanePreviewModes]
  );

  const minimizePane = React.useCallback(
    async (pane: WorkbenchPane) => {
      setPaneIconMenu(null);
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: false }));
      await setPaneLifecycleState(pane, "minimized");
      const state = liveStatesRef.current[pane.pane_id];
      if (state?.attached) {
        await runLiveCommand(
          setRuntimePaneBounds(
            {
              pane_id: pane.pane_id,
              bounds: { x: 0, y: 0, w: 1, h: 1 },
              visible: false,
            },
            { timeoutMs: 1200 }
          ),
          { silent: true }
        );
      }
    },
    [liveStatesRef, runLiveCommand, setPaneAutoLiveDisabled, setPaneIconMenu, setPaneLifecycleState]
  );

  const closePaneToIcon = React.useCallback(
    async (pane: WorkbenchPane, quickResumeEnabled: boolean) => {
      setPaneIconMenu(null);
      await detachLive(pane.pane_id, { skipCache: !quickResumeEnabled });
      setPaneAutoLiveDisabled((prev) => ({ ...prev, [pane.pane_id]: true }));
      setPanePreviewModes((prev) => ({ ...prev, [pane.pane_id]: "offline" }));
      await setPaneLifecycleState(pane, "closed");
    },
    [detachLive, setPaneAutoLiveDisabled, setPaneIconMenu, setPaneLifecycleState, setPanePreviewModes]
  );

  const toggleMaximizePane = React.useCallback(
    async (pane: WorkbenchPane) => {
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
        [pane.pane_id]: { x: pane.x, y: pane.y, w: pane.w, h: pane.h },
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
    },
    [canvasRef, desktopCameraRef, maximizedPanes, persistPaneLayout, setMaximizedPanes, setWorkbenchPanes]
  );

  return {
    setPaneQuickResumeEnabled,
    restorePaneFromIcon,
    minimizePane,
    closePaneToIcon,
    toggleMaximizePane,
  };
}
