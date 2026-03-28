import React from "react";

import { setActiveShellTabCommand } from "./domainCommandContracts";
import type { WorkbenchTab } from "./workbenchShell";

type SetState<T> = React.Dispatch<React.SetStateAction<T>>;

type UseWorkbenchTabActionsOptions = {
  activeWorkspaceId: string;
  activeTabId: string;
  setActiveTabId: (tabId: string) => void;
  setWorkbenchTabs: SetState<WorkbenchTab[]>;
  setWorkspaceActionError: (message: string) => void;
  updateDesktopNodesForTab: (tabId: string, patch: Record<string, any>) => Promise<void>;
  reconcileEdgeDriftForTab: (tabId: string, currentUrl: string) => Promise<void>;
};

export function useWorkbenchTabActions({
  activeWorkspaceId,
  activeTabId,
  setActiveTabId,
  setWorkbenchTabs,
  setWorkspaceActionError,
  updateDesktopNodesForTab,
  reconcileEdgeDriftForTab,
}: UseWorkbenchTabActionsOptions) {
  const setActiveTabRaw = React.useCallback(
    async (tabId: string) => {
      setActiveTabId(tabId);
      if (!activeWorkspaceId || !tabId) return;
      try {
        await setActiveShellTabCommand(activeWorkspaceId, tabId);
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [activeWorkspaceId, setActiveTabId, setWorkspaceActionError]
  );

  const selectTab = React.useCallback(
    async (tabId: string, opts?: { skipCache?: boolean }) => {
      void opts;
      if (!tabId || tabId === activeTabId) return;
      await setActiveTabRaw(tabId);
    },
    [activeTabId, setActiveTabRaw]
  );

  const updateTabUrl = React.useCallback(
    async (tabId: string, nextUrl: string) => {
      if (!tabId) return;
      setWorkbenchTabs((prev) =>
        prev.map((tab) => (tab.tab_id === tabId ? { ...tab, url_last: nextUrl } : tab))
      );
      try {
        await updateDesktopNodesForTab(tabId, { url: nextUrl });
        await reconcileEdgeDriftForTab(tabId, nextUrl);
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [reconcileEdgeDriftForTab, setWorkbenchTabs, setWorkspaceActionError, updateDesktopNodesForTab]
  );

  const updateTabTitle = React.useCallback(
    async (tabId: string, nextTitle: string) => {
      if (!tabId) return;
      setWorkbenchTabs((prev) =>
        prev.map((tab) => (tab.tab_id === tabId ? { ...tab, title_last: nextTitle } : tab))
      );
      try {
        await updateDesktopNodesForTab(tabId, { title: nextTitle });
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [setWorkbenchTabs, setWorkspaceActionError, updateDesktopNodesForTab]
  );

  const updateTabResumeState = React.useCallback(
    async (tabId: string, resumeState: string) => {
      if (!tabId) return;
      setWorkbenchTabs((prev) =>
        prev.map((tab) => (tab.tab_id === tabId ? { ...tab, resume_state: resumeState } : tab))
      );
      try {
        await updateDesktopNodesForTab(tabId, { resume_state: resumeState });
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [setWorkbenchTabs, setWorkspaceActionError, updateDesktopNodesForTab]
  );

  return {
    setActiveTabRaw,
    selectTab,
    updateTabUrl,
    updateTabTitle,
    updateTabResumeState,
  };
}
