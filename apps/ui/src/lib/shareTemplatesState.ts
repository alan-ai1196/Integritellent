import { useState } from "react";

import {
  exportShareTemplateCommand,
  importShareTemplateCommand,
} from "./domainCommandContracts";
import { listTemplates } from "./domainQueryContracts";
import {
  openShellPath,
  pickShellDirectory,
  pickShellFile,
} from "./infrastructureCommandContracts";

export type TemplateIncludes = {
  urls: boolean;
  scroll: boolean;
  screenshot: boolean;
  mhtml: boolean;
};

export type ShareExportResponse = {
  ok: boolean;
  output_dir?: string;
  zip_path?: string;
  readme_path?: string;
  share_card_path?: string;
  share_card_text?: string;
};

export type ShareImportResponse = {
  ok: boolean;
  workspace_id?: string;
  workspace_root?: string;
  imported_content_types?: string[];
  env_conflict_policy_applied?: string;
};

export type ShareImportOptions = {
  selectedContentTypes: string[];
  workspaceConflictPolicy: "copy" | "overwrite";
  envConflictPolicy: "copy";
};

export type TemplateEntry = {
  id: string;
  name: string;
  description?: string;
  tab_count?: number;
  pane_count?: number;
  included?: TemplateIncludes;
  zip_path: string;
  folder_path?: string;
  readme_path?: string;
  share_card_path?: string;
  source: "built_in" | "user";
};

type TemplateListResponse = {
  ok: boolean;
  built_in?: TemplateEntry[];
  user?: TemplateEntry[];
};

type PickPathResponse = { ok: boolean; path?: string; canceled?: boolean };

type ShareTemplatesStateDeps = {
  onImportedWorkspace?: (workspaceId: string) => Promise<void>;
};

export function useShareTemplatesState(deps?: ShareTemplatesStateDeps) {
  const [shareName, setShareName] = useState<string>("Integritellent Template");
  const [shareDescription, setShareDescription] = useState<string>("");
  const [shareOutDir, setShareOutDir] = useState<string>("");
  const [shareExportDir, setShareExportDir] = useState<string>("");
  const [shareZipPath, setShareZipPath] = useState<string>("");
  const [shareReadmePath, setShareReadmePath] = useState<string>("");
  const [shareShareCardPath, setShareShareCardPath] = useState<string>("");
  const [shareCardText, setShareCardText] = useState<string>("");
  const [shareExporting, setShareExporting] = useState<boolean>(false);
  const [shareExportError, setShareExportError] = useState<string>("");
  const [shareImporting, setShareImporting] = useState<boolean>(false);
  const [shareImportError, setShareImportError] = useState<string>("");
  const [shareImportBanner, setShareImportBanner] = useState<string>("");
  const [templatesBuiltIn, setTemplatesBuiltIn] = useState<TemplateEntry[]>([]);
  const [templatesUser, setTemplatesUser] = useState<TemplateEntry[]>([]);
  const [templatesLoading, setTemplatesLoading] = useState<boolean>(false);
  const [templatesError, setTemplatesError] = useState<string>("");

  async function pickShareFolder() {
    setShareExportError("");
    try {
      const resp = await pickShellDirectory<PickPathResponse>({
        title: "Select Template Export Folder",
      });
      if (resp.canceled || !resp.path) return;
      setShareOutDir(resp.path);
    } catch (e) {
      setShareExportError((e as Error).message);
    }
  }

  async function exportShareTemplate(
    activeWorkspaceId: string,
    includes: TemplateIncludes
  ) {
    setShareExporting(true);
    setShareExportError("");
    try {
      if (!activeWorkspaceId) {
        throw new Error("Select a workspace to export.");
      }
      const params: Record<string, any> = {
        workspace_id: activeWorkspaceId,
        name: shareName,
        description: shareDescription,
        include_urls: includes.urls,
        include_scroll: includes.scroll,
        include_screenshot: includes.screenshot,
        include_mhtml: includes.mhtml,
      };
      if (shareOutDir) {
        params.out_dir = shareOutDir;
      }
      const resp = await exportShareTemplateCommand<ShareExportResponse>(params);
      setShareExportDir(resp.output_dir ?? "");
      setShareZipPath(resp.zip_path ?? "");
      setShareReadmePath(resp.readme_path ?? "");
      setShareShareCardPath(resp.share_card_path ?? "");
      setShareCardText(resp.share_card_text ?? "");
    } catch (e) {
      setShareExportError((e as Error).message);
    } finally {
      setShareExporting(false);
    }
  }

  async function openShareFolder() {
    const target = shareExportDir || shareOutDir || shareZipPath;
    if (!target) return;
    const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
    const folder = lastSlash > 0 ? target.slice(0, lastSlash) : target;
    await openShellPath(folder);
  }

  async function copyShareMessage() {
    if (!shareCardText) return;
    try {
      await navigator.clipboard.writeText(shareCardText);
    } catch {
    }
  }

  async function importTemplateZip(zipPath: string, options?: ShareImportOptions) {
    const resp = await importShareTemplateCommand<ShareImportResponse>({
      zip_path: zipPath,
      selected_content_types: options?.selectedContentTypes ?? [],
      workspace_conflict_policy: options?.workspaceConflictPolicy ?? "copy",
      env_conflict_policy: "copy",
    });
    const importedTypes = Array.isArray(resp.imported_content_types)
      ? resp.imported_content_types
      : [];
    const envPolicy =
      typeof resp.env_conflict_policy_applied === "string"
        ? resp.env_conflict_policy_applied
        : "copy";
    setShareImportBanner(
      importedTypes.length
        ? `Imported share contents: ${importedTypes.join(", ")} (env conflicts: ${envPolicy})`
        : "Imported share."
    );
    if (resp.workspace_id && deps?.onImportedWorkspace) {
      await deps.onImportedWorkspace(resp.workspace_id);
    }
  }

  async function importShareTemplate() {
    setShareImporting(true);
    setShareImportError("");
    try {
      const pick = await pickShellFile<PickPathResponse>({
        title: "Select Integritellent Share",
        filter_name: "Integritellent Share",
        filter_pattern: "*.integrishare;*.integritellent-template.zip",
      });
      if (pick.canceled || !pick.path) {
        return;
      }
      const importWorkspaceLayout = window.confirm(
        "Import workspace layout?\nOK = import workspace layout\nCancel = skip workspace layout"
      );
      const importEnvMetadata = window.confirm(
        "Import environment metadata?\nOK = import env metadata\nCancel = skip env metadata"
      );
      let importOfflineAssets = false;
      let importWorkspaceSnapshots = false;
      let importPaneSnapshots = false;
      if (importWorkspaceLayout) {
        importOfflineAssets = window.confirm(
          "Import offline assets (MHTML/screenshots) with workspace layout?\nOK = import\nCancel = skip"
        );
        importWorkspaceSnapshots = window.confirm(
          "Import workspace snapshots?\nOK = import\nCancel = skip"
        );
        importPaneSnapshots = window.confirm(
          "Import pane snapshots?\nOK = import\nCancel = skip"
        );
      }

      const selectedContentTypes: string[] = [];
      if (importWorkspaceLayout) selectedContentTypes.push("workspace_layout");
      if (importEnvMetadata) selectedContentTypes.push("env_metadata");
      if (importOfflineAssets) selectedContentTypes.push("offline_assets");
      if (importWorkspaceSnapshots) selectedContentTypes.push("snapshots_workspace");
      if (importPaneSnapshots) selectedContentTypes.push("snapshots_pane");

      if (!selectedContentTypes.length) {
        setShareImportError("Import canceled: no content type selected.");
        return;
      }

      const workspaceConflictPolicy: "copy" | "overwrite" =
        importWorkspaceLayout &&
        window.confirm(
          "Workspace name conflict policy:\nOK = overwrite existing workspace with same name\nCancel = import as new copy"
        )
          ? "overwrite"
          : "copy";
      let envConflictPolicy: "copy" = "copy";
      if (importEnvMetadata) {
        const continueImport = window.confirm(
          "Environment conflicts are imported as NEW COPY by default.\nExisting environments are never overwritten in v1.\n\nContinue?"
        );
        if (!continueImport) {
          setShareImportError("Import canceled before environment conflict handling.");
          return;
        }
        envConflictPolicy = "copy";
      }

      await importTemplateZip(pick.path, {
        selectedContentTypes,
        workspaceConflictPolicy,
        envConflictPolicy,
      });
    } catch (e) {
      setShareImportError((e as Error).message);
    } finally {
      setShareImporting(false);
    }
  }

  async function importTemplateFromList(zipPath: string) {
    setTemplatesError("");
    try {
      await importTemplateZip(zipPath);
    } catch (e) {
      setTemplatesError((e as Error).message);
    }
  }

  async function refreshTemplates() {
    setTemplatesLoading(true);
    setTemplatesError("");
    try {
      const resp = await listTemplates<TemplateListResponse>();
      setTemplatesBuiltIn(resp.built_in ?? []);
      setTemplatesUser(resp.user ?? []);
    } catch (e) {
      setTemplatesError((e as Error).message);
    } finally {
      setTemplatesLoading(false);
    }
  }

  return {
    shareName,
    setShareName,
    shareDescription,
    setShareDescription,
    shareOutDir,
    shareExportDir,
    shareZipPath,
    shareReadmePath,
    shareShareCardPath,
    shareCardText,
    shareExporting,
    shareExportError,
    setShareExportError,
    shareImporting,
    shareImportError,
    shareImportBanner,
    templatesBuiltIn,
    templatesUser,
    templatesLoading,
    templatesError,
    setTemplatesError,
    setShareImportBanner,
    applyShareExportResponse: (resp: ShareExportResponse) => {
      setShareExportDir(resp.output_dir ?? "");
      setShareZipPath(resp.zip_path ?? "");
      setShareReadmePath(resp.readme_path ?? "");
      setShareShareCardPath(resp.share_card_path ?? "");
      setShareCardText(resp.share_card_text ?? "");
    },
    pickShareFolder,
    exportShareTemplate,
    openShareFolder,
    copyShareMessage,
    importShareTemplate,
    importTemplateFromList,
    refreshTemplates,
  };
}
