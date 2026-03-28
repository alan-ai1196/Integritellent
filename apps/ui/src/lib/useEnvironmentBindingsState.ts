import {
  bindPaneEnvironmentCommand,
  createEnvironmentCommand,
  exportShareTemplateCommand,
  setDefaultEnvironmentCommand,
  deleteEnvironmentCommand,
} from "./domainCommandContracts";
import { listEnvironments } from "./domainQueryContracts";
import type {
  EnvironmentRow,
  EnvStateResponse,
  PaneEnvironmentBinding,
} from "./workbenchShell";
import type { ShareExportResponse } from "./shareTemplatesState";
import { useState } from "react";

type UseEnvironmentBindingsStateOptions = {
  activeWorkspaceId: string;
  shareOutDir: string;
  applyShareExportResponse: (response: ShareExportResponse) => void;
  setShareExportError: (message: string) => void;
  onActionError: (message: string) => void;
  onNotice: (message: string) => void;
};

export function useEnvironmentBindingsState({
  activeWorkspaceId,
  shareOutDir,
  applyShareExportResponse,
  setShareExportError,
  onActionError,
  onNotice,
}: UseEnvironmentBindingsStateOptions) {
  const [environments, setEnvironments] = useState<EnvironmentRow[]>([]);
  const [defaultEnvId, setDefaultEnvId] = useState<string>("env_default");
  const [paneEnvBindings, setPaneEnvBindings] = useState<Record<string, string>>({});

  async function loadEnvState() {
    try {
      const response = await listEnvironments<EnvStateResponse>();
      if (!response.ok) return;
      const envs = response.environments ?? [];
      const bindings = response.pane_env_bindings ?? [];
      const nextMap: Record<string, string> = {};
      for (const row of bindings) {
        if (row.pane_id && row.env_id) {
          nextMap[row.pane_id] = row.env_id;
        }
      }
      setEnvironments(envs);
      setPaneEnvBindings(nextMap);
      const fallbackDefault =
        envs.find((env) => env.is_default)?.env_id || envs[0]?.env_id || "env_default";
      setDefaultEnvId(response.default_env_id || fallbackDefault);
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
      const response = await bindPaneEnvironmentCommand<{ binding?: PaneEnvironmentBinding }>(
        paneId,
        envId
      );
      if (response?.ok && response.binding) {
        setPaneEnvBindings((prev) => ({
          ...prev,
          [response.binding!.pane_id]: response.binding!.env_id,
        }));
      } else {
        setPaneEnvBindings((prev) => ({ ...prev, [paneId]: envId }));
      }
    } catch (error) {
      onActionError((error as Error).message);
    }
  }

  async function createEnvironment(name: string) {
    try {
      await createEnvironmentCommand({ name: name.trim() || "Environment", set_default: false });
      await loadEnvState();
    } catch (error) {
      onActionError((error as Error).message);
    }
  }

  async function setDefaultEnvironment(envId: string) {
    try {
      await setDefaultEnvironmentCommand(envId);
      await loadEnvState();
    } catch (error) {
      onActionError((error as Error).message);
    }
  }

  async function deleteEnvironment(envId: string) {
    if (!envId) return;
    const target = environments.find((row) => row.env_id === envId) ?? null;
    const confirmed = window.confirm(
      `Delete environment "${target?.name || envId}"?\nThis rebinds affected panes to another environment and cannot be undone.`
    );
    if (!confirmed) return;
    try {
      await deleteEnvironmentCommand(envId);
      await loadEnvState();
      onNotice("Environment deleted.");
    } catch (error) {
      onActionError((error as Error).message);
    }
  }

  async function exportEnvironmentMetadataShare() {
    try {
      if (!activeWorkspaceId) {
        throw new Error("Select a workspace before exporting share.");
      }
      const params: Record<string, any> = {
        workspace_id: activeWorkspaceId,
        name: "Environment Share",
        description: "Environment metadata export",
        include_urls: false,
        include_scroll: false,
        include_screenshot: false,
        include_mhtml: false,
      };
      if (shareOutDir) {
        params.out_dir = shareOutDir;
      }
      const response = await exportShareTemplateCommand<ShareExportResponse>(params);
      applyShareExportResponse(response);
      onNotice("Share exported. You can import it from Import Share...");
    } catch (error) {
      setShareExportError((error as Error).message);
    }
  }

  return {
    environments,
    defaultEnvId,
    paneEnvBindings,
    loadEnvState,
    effectiveDefaultEnvId,
    bindPaneToEnvironment,
    createEnvironment,
    setDefaultEnvironment,
    deleteEnvironment,
    exportEnvironmentMetadataShare,
  };
}
