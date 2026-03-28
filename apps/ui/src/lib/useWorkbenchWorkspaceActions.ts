import { useCallback } from "react";
import {
  copyWorkspaceCommand,
  createWorkspaceCommand,
  deleteWorkspaceCommand,
  setDefaultWorkspaceCommand,
  switchWorkspaceCommand,
  updateWorkspaceCommand,
} from "./domainCommandContracts";
import type { WorkbenchWorkspace } from "./workbenchShell";

type SetState<T> = (value: T | ((prev: T) => T)) => void;

type UseWorkbenchWorkspaceActionsOptions = {
  activeWorkspaceId: string;
  workspaces: WorkbenchWorkspace[];
  workspaceCreating: boolean;
  liveStatesCount: number;
  setWorkspaces: SetState<WorkbenchWorkspace[]>;
  setWorkspaceCreating: (value: boolean) => void;
  setWorkspaceActionError: (message: string) => void;
  loadWorkbenchState: () => Promise<void>;
  maybeCacheLiveTab: (reason: string, paneId?: string) => Promise<void>;
  detachAllLive: (opts?: { skipCache?: boolean }) => Promise<void>;
  resetForWorkspaceSwitch: (workspaceId: string) => void;
};

export function useWorkbenchWorkspaceActions({
  activeWorkspaceId,
  workspaces,
  workspaceCreating,
  liveStatesCount,
  setWorkspaces,
  setWorkspaceCreating,
  setWorkspaceActionError,
  loadWorkbenchState,
  maybeCacheLiveTab,
  detachAllLive,
  resetForWorkspaceSwitch,
}: UseWorkbenchWorkspaceActionsOptions) {
  const switchWorkspace = useCallback(
    async (workspaceId: string) => {
      if (!workspaceId || workspaceId === activeWorkspaceId) return;
      setWorkspaceActionError("");
      if (liveStatesCount > 0) {
        await maybeCacheLiveTab("workspace_switch");
        await detachAllLive({ skipCache: true });
      }
      resetForWorkspaceSwitch(workspaceId);
      try {
        await switchWorkspaceCommand(workspaceId);
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      } finally {
        await loadWorkbenchState();
      }
    },
    [
      activeWorkspaceId,
      detachAllLive,
      liveStatesCount,
      loadWorkbenchState,
      maybeCacheLiveTab,
      resetForWorkspaceSwitch,
      setWorkspaceActionError,
    ]
  );

  const createWorkspace = useCallback(async () => {
    if (workspaceCreating) {
      return;
    }
    setWorkspaceCreating(true);
    setWorkspaceActionError("");
    try {
      const existingCount = workspaces.length;
      const autoName = existingCount === 0 ? "My Workspace" : `Workspace ${existingCount + 1}`;
      const response = await createWorkspaceCommand<{ workspace: WorkbenchWorkspace }>(
        {
          name: autoName,
          set_default: workspaces.length === 0,
        },
        { timeoutMs: 15000 }
      );
      const workspace = response.workspace;
      setWorkspaces((prev) => [...prev, workspace]);
      await switchWorkspace(workspace.workspace_id);
    } catch (error) {
      const message = (error as Error).message || "Failed to create workspace";
      setWorkspaceActionError(message);
    } finally {
      setWorkspaceCreating(false);
    }
  }, [
    setWorkspaceActionError,
    setWorkspaceCreating,
    setWorkspaces,
    switchWorkspace,
    workspaceCreating,
    workspaces.length,
  ]);

  const renameWorkspace = useCallback(
    async (workspace: WorkbenchWorkspace) => {
      const name = window.prompt("Rename workspace", workspace.name);
      if (name === null) return;
      setWorkspaceActionError("");
      try {
        const response = await updateWorkspaceCommand<{ workspace: WorkbenchWorkspace }>({
          workspace_id: workspace.workspace_id,
          name: name.trim() || workspace.name,
        });
        setWorkspaces((prev) =>
          prev.map((row) =>
            row.workspace_id === workspace.workspace_id ? response.workspace : row
          )
        );
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [setWorkspaceActionError, setWorkspaces]
  );

  const copyWorkspace = useCallback(
    async (workspace: WorkbenchWorkspace) => {
      const name = window.prompt("Copy workspace as", `Copy of ${workspace.name}`);
      if (name === null) return;
      setWorkspaceActionError("");
      try {
        await copyWorkspaceCommand(workspace.workspace_id, name.trim());
        await loadWorkbenchState();
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [loadWorkbenchState, setWorkspaceActionError]
  );

  const deleteWorkspace = useCallback(
    async (workspace: WorkbenchWorkspace) => {
      if (!window.confirm(`Delete workspace "${workspace.name}"?`)) return;
      setWorkspaceActionError("");
      try {
        await deleteWorkspaceCommand(workspace.workspace_id);
        await loadWorkbenchState();
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [loadWorkbenchState, setWorkspaceActionError]
  );

  const setDefaultWorkspace = useCallback(
    async (workspaceId: string) => {
      if (!workspaceId) return;
      setWorkspaceActionError("");
      try {
        await setDefaultWorkspaceCommand(workspaceId);
        await loadWorkbenchState();
      } catch (error) {
        setWorkspaceActionError((error as Error).message);
      }
    },
    [loadWorkbenchState, setWorkspaceActionError]
  );

  return {
    createWorkspace,
    renameWorkspace,
    copyWorkspace,
    deleteWorkspace,
    setDefaultWorkspace,
    switchWorkspace,
  };
}
