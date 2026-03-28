import React from "react";

import { focusShellPaneCommand } from "./domainCommandContracts";
import { detachRuntimePane } from "./liveRuntimeContracts";
import type { DesktopNode, LivePaneState, WorkbenchPane } from "./workbenchShell";

type SetState<T> = React.Dispatch<React.SetStateAction<T>>;

type UseWorkbenchPaneMutationActionsOptions = {
  activeWorkspaceId: string;
  activeTabId: string;
  paneIconMenu: { paneId: string; state: "minimized" | "closed"; x: number; y: number } | null;
  panePreviewModes: Record<string, "screenshot" | "offline">;
  liveStates: Record<string, LivePaneState>;
  maximizedPanes: Record<string, { x: number; y: number; w: number; h: number }>;
  paneAutoLiveDisabled: Record<string, boolean>;
  panesRef: React.MutableRefObject<WorkbenchPane[]>;
  closingPanesRef: React.MutableRefObject<Set<string>>;
  liveAttachPendingRef: React.MutableRefObject<Set<string>>;
  liveBoundsPendingRef: React.MutableRefObject<Set<string>>;
  liveBoundsInFlightRef: React.MutableRefObject<Set<string>>;
  liveBoundsLastSentKeyRef: React.MutableRefObject<Record<string, string>>;
  setPaneIconMenu: (value: { paneId: string; state: "minimized" | "closed"; x: number; y: number } | null) => void;
  setWorkbenchPanes: SetState<WorkbenchPane[]>;
  setPanePreviewModes: SetState<Record<string, "screenshot" | "offline">>;
  setLiveStates: SetState<Record<string, LivePaneState>>;
  setMaximizedPanes: SetState<Record<string, { x: number; y: number; w: number; h: number }>>;
  setPaneAutoLiveDisabled: SetState<Record<string, boolean>>;
  setDesktopNodes: SetState<DesktopNode[]>;
  setWorkspaceActionError: (message: string) => void;
  findDesktopNodeForPane: (pane: WorkbenchPane) => DesktopNode | null;
  setActiveTabRaw: (tabId: string) => Promise<void>;
  runLiveCommand: <T extends Record<string, any>>(promise: Promise<T>, opts?: { silent?: boolean }) => Promise<T | null>;
  markNodeEdgesBroken: (nodeId: string) => Promise<void>;
  deleteDesktopNode: (nodeId: string) => Promise<void>;
  syncLiveBounds: (paneId: string) => Promise<void>;
  updateDesktopNode: (nodeId: string, patch: Record<string, any>) => Promise<DesktopNode>;
};

export function useWorkbenchPaneMutationActions({
  activeWorkspaceId,
  activeTabId,
  paneIconMenu,
  panePreviewModes,
  liveStates,
  maximizedPanes,
  paneAutoLiveDisabled,
  panesRef,
  closingPanesRef,
  liveAttachPendingRef,
  liveBoundsPendingRef,
  liveBoundsInFlightRef,
  liveBoundsLastSentKeyRef,
  setPaneIconMenu,
  setWorkbenchPanes,
  setPanePreviewModes,
  setLiveStates,
  setMaximizedPanes,
  setPaneAutoLiveDisabled,
  setDesktopNodes,
  setWorkspaceActionError,
  findDesktopNodeForPane,
  setActiveTabRaw,
  runLiveCommand,
  markNodeEdgesBroken,
  deleteDesktopNode,
  syncLiveBounds,
  updateDesktopNode,
}: UseWorkbenchPaneMutationActionsOptions) {
  const persistPaneLayout = React.useCallback(
    async (pane: WorkbenchPane) => {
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
    },
    [setWorkspaceActionError, syncLiveBounds, updateDesktopNode]
  );

  const focusPane = React.useCallback(
    async (paneId: string) => {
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
        await focusShellPaneCommand(activeWorkspaceId, paneId);
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [activeTabId, activeWorkspaceId, panesRef, setActiveTabRaw, setWorkbenchPanes, setWorkspaceActionError]
  );

  const deletePane = React.useCallback(
    async (paneId: string) => {
      if (!paneId) return;
      setWorkspaceActionError("");
      if (paneIconMenu?.paneId === paneId) {
        setPaneIconMenu(null);
      }
      const pane = panesRef.current.find((item) => item.pane_id === paneId) || null;
      const node = pane ? findDesktopNodeForPane(pane) : null;
      const hadPreviewMode = Object.prototype.hasOwnProperty.call(panePreviewModes, paneId);
      const prevPreviewMode = panePreviewModes[paneId];
      const hadLiveState = Object.prototype.hasOwnProperty.call(liveStates, paneId);
      const prevLiveState = liveStates[paneId];
      const hadMaximized = Object.prototype.hasOwnProperty.call(maximizedPanes, paneId);
      const prevMaximized = maximizedPanes[paneId];
      const hadAutoLiveDisabled = Object.prototype.hasOwnProperty.call(
        paneAutoLiveDisabled,
        paneId
      );
      const prevAutoLiveDisabled = paneAutoLiveDisabled[paneId];
      let paneDeleted = false;

      closingPanesRef.current.add(paneId);
      liveAttachPendingRef.current.delete(paneId);
      liveBoundsPendingRef.current.delete(paneId);
      liveBoundsInFlightRef.current.delete(paneId);
      delete liveBoundsLastSentKeyRef.current[paneId];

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

      try {
        if (liveStates[paneId]?.attached) {
          await runLiveCommand(detachRuntimePane(paneId, { timeoutMs: 2000 }), { silent: true });
        }
        if (node) {
          await markNodeEdgesBroken(node.node_id);
        }
        await deleteDesktopNode(paneId);
        paneDeleted = true;
        if (node) {
          setDesktopNodes((prev) => prev.filter((row) => row.node_id !== node.node_id));
        }
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
        if (!paneDeleted && pane) {
          setWorkbenchPanes((prev) => {
            if (prev.some((row) => row.pane_id === pane.pane_id)) {
              return prev;
            }
            return [...prev, pane].sort((a, b) => a.z_index - b.z_index);
          });
          if (hadPreviewMode) {
            setPanePreviewModes((prev) => ({ ...prev, [paneId]: prevPreviewMode }));
          }
          if (hadLiveState) {
            setLiveStates((prev) => ({ ...prev, [paneId]: prevLiveState }));
          }
          if (hadMaximized) {
            setMaximizedPanes((prev) => ({ ...prev, [paneId]: prevMaximized }));
          }
          if (hadAutoLiveDisabled) {
            setPaneAutoLiveDisabled((prev) => ({ ...prev, [paneId]: prevAutoLiveDisabled }));
          }
        }
      } finally {
        closingPanesRef.current.delete(paneId);
      }
    },
    [
      closingPanesRef,
      deleteDesktopNode,
      findDesktopNodeForPane,
      liveAttachPendingRef,
      liveBoundsInFlightRef,
      liveBoundsLastSentKeyRef,
      liveBoundsPendingRef,
      liveStates,
      markNodeEdgesBroken,
      maximizedPanes,
      paneAutoLiveDisabled,
      paneIconMenu,
      panePreviewModes,
      panesRef,
      runLiveCommand,
      setDesktopNodes,
      setLiveStates,
      setMaximizedPanes,
      setPaneAutoLiveDisabled,
      setPaneIconMenu,
      setPanePreviewModes,
      setWorkbenchPanes,
      setWorkspaceActionError,
    ]
  );

  return {
    persistPaneLayout,
    focusPane,
    deletePane,
  };
}
