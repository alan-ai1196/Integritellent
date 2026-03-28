import React from "react";
import { reorderShellTabsCommand } from "./domainCommandContracts";
import type { WorkbenchTab } from "./workbenchShell";

type UseWorkbenchTabDragDropOptions = {
  activeWorkspaceId: string;
  sortedWorkbenchTabs: WorkbenchTab[];
  setWorkbenchTabs: React.Dispatch<React.SetStateAction<WorkbenchTab[]>>;
  setWorkspaceActionError: (message: string) => void;
  tabDragMime: string;
};

export function useWorkbenchTabDragDrop({
  activeWorkspaceId,
  sortedWorkbenchTabs,
  setWorkbenchTabs,
  setWorkspaceActionError,
  tabDragMime,
}: UseWorkbenchTabDragDropOptions) {
  const [draggingTabId, setDraggingTabId] = React.useState<string | null>(null);
  const [tabDropTargetId, setTabDropTargetId] = React.useState<string | null>(null);
  const draggingTabIdRef = React.useRef<string | null>(null);

  const reorderTabs = React.useCallback(
    async (sourceId: string, targetId: string) => {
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
          position: idx,
        }))
      );
      try {
        await reorderShellTabsCommand(activeWorkspaceId, orderedIds);
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [activeWorkspaceId, setWorkbenchTabs, setWorkspaceActionError, sortedWorkbenchTabs]
  );

  const getDraggedTabId = React.useCallback(
    (event: React.DragEvent) => {
      if (draggingTabIdRef.current) return draggingTabIdRef.current;
      try {
        return event.dataTransfer.getData(tabDragMime) || event.dataTransfer.getData("text/plain");
      } catch {
        return "";
      }
    },
    [tabDragMime]
  );

  const handleTabDragStart = React.useCallback(
    (tabId: string, event: React.DragEvent) => {
      setDraggingTabId(tabId);
      draggingTabIdRef.current = tabId;
      event.dataTransfer.setData(tabDragMime, tabId);
      event.dataTransfer.setData("text/plain", tabId);
      event.dataTransfer.effectAllowed = "copyMove";
    },
    [tabDragMime]
  );

  const handleTabDragOver = React.useCallback(
    (tabId: string, event: React.DragEvent) => {
      const sourceId = getDraggedTabId(event);
      if (!sourceId || sourceId === tabId) return;
      event.preventDefault();
      event.dataTransfer.dropEffect = "move";
      setTabDropTargetId(tabId);
    },
    [getDraggedTabId]
  );

  const handleTabDrop = React.useCallback(
    async (tabId: string, event: React.DragEvent) => {
      event.preventDefault();
      const sourceId = getDraggedTabId(event);
      if (!sourceId || sourceId === tabId) return;
      await reorderTabs(sourceId, tabId);
      setTabDropTargetId(null);
    },
    [getDraggedTabId, reorderTabs]
  );

  const clearTabDragState = React.useCallback(() => {
    setDraggingTabId(null);
    setTabDropTargetId(null);
    draggingTabIdRef.current = null;
  }, []);

  const handleTabDragEnd = React.useCallback(() => {
    clearTabDragState();
  }, [clearTabDragState]);

  return {
    draggingTabId,
    tabDropTargetId,
    getDraggedTabId,
    handleTabDragStart,
    handleTabDragOver,
    handleTabDrop,
    handleTabDragEnd,
    clearTabDragState,
  };
}
