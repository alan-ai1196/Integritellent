import { useState } from "react";

import {
  collectDiagnosticsBundle,
  openShellPath,
} from "./infrastructureCommandContracts";
import { getSystemBuildInfo } from "./infrastructureQueryContracts";

export type BuildInfoResponse = {
  ok: boolean;
  version?: string;
  app_version: string;
  commit: string;
  build_timestamp_utc: string;
  build_config: string;
  cef_version: string;
  db_schema_version: number;
  appdata_root?: string;
  ui_root?: string;
  templates_dir?: string;
  portable_ui_leakage?: boolean;
  migrations_applied?: { version: number; applied_at_ms: number }[];
  paths?: {
    workspace_root?: string;
    workspace_db?: string;
    logs_dir?: string;
  };
};

export function buildAboutText(info?: BuildInfoResponse | null) {
  if (!info) return "";
  const migrations =
    info.migrations_applied?.map((row) => row.version).join(", ") ?? "";
  const paths = info.paths ?? {};
  const version = info.version || info.app_version || "";
  const lines = [
    `version: ${version}`,
    `app_version: ${info.app_version || ""}`,
    `commit: ${info.commit || ""}`,
    `build_timestamp_utc: ${info.build_timestamp_utc || ""}`,
    `build_config: ${info.build_config || ""}`,
    `cef_version: ${info.cef_version || ""}`,
    `db_schema_version: ${info.db_schema_version ?? ""}`,
    `migrations_applied: ${migrations || "-"}`,
    `appdata_root: ${info.appdata_root ?? ""}`,
    `ui_root: ${info.ui_root ?? ""}`,
    `templates_dir: ${info.templates_dir ?? ""}`,
    `portable_ui_leakage: ${info.portable_ui_leakage ? "true" : "false"}`,
    `workspace_root: ${paths.workspace_root ?? ""}`,
    `workspace_db: ${paths.workspace_db ?? ""}`,
    `logs_dir: ${paths.logs_dir ?? ""}`,
  ];
  return lines.join("\n");
}

export function useAboutSupportState() {
  const [buildInfo, setBuildInfo] = useState<BuildInfoResponse | null>(null);
  const [buildInfoLoading, setBuildInfoLoading] = useState<boolean>(false);
  const [buildInfoError, setBuildInfoError] = useState<string>("");
  const [buildInfoCopied, setBuildInfoCopied] = useState<string>("");
  const [supportIncludeDb, setSupportIncludeDb] = useState<boolean>(false);
  const [supportIncludeFullActions, setSupportIncludeFullActions] =
    useState<boolean>(false);
  const [supportIncludeSnapshots, setSupportIncludeSnapshots] =
    useState<boolean>(false);
  const [supportRedactUrls, setSupportRedactUrls] = useState<boolean>(true);
  const [supportExporting, setSupportExporting] = useState<boolean>(false);
  const [supportError, setSupportError] = useState<string>("");
  const [supportPath, setSupportPath] = useState<string>("");
  const [supportDir, setSupportDir] = useState<string>("");

  async function refreshBuildInfo() {
    setBuildInfoLoading(true);
    setBuildInfoError("");
    try {
      const resp = await getSystemBuildInfo<BuildInfoResponse>();
      setBuildInfo(resp);
    } catch (e) {
      setBuildInfoError((e as Error).message);
    } finally {
      setBuildInfoLoading(false);
    }
  }

  async function copyBuildInfo() {
    const text = buildAboutText(buildInfo);
    if (!text) return;
    try {
      await navigator.clipboard.writeText(text);
      setBuildInfoCopied("Copied.");
    } catch {
      setBuildInfoCopied("Copy failed.");
    }
    window.setTimeout(() => setBuildInfoCopied(""), 1500);
  }

  async function exportSupportBundle() {
    setSupportExporting(true);
    setSupportError("");
    try {
      const resp = await collectDiagnosticsBundle<{ path?: string; dir?: string }>({
        include_db: supportIncludeDb,
        include_full_actions: supportIncludeFullActions,
        include_snapshots: supportIncludeSnapshots,
        redact_urls: supportRedactUrls,
      });
      setSupportPath(resp.path ?? "");
      setSupportDir(resp.dir ?? "");
    } catch (e) {
      setSupportError((e as Error).message);
    } finally {
      setSupportExporting(false);
    }
  }

  async function openSupportFolder() {
    const target = supportDir || supportPath;
    if (!target) return;
    const lastSlash = Math.max(target.lastIndexOf("\\"), target.lastIndexOf("/"));
    const folder = supportDir || (lastSlash > 0 ? target.slice(0, lastSlash) : target);
    try {
      await openShellPath(folder);
    } catch (e) {
      setSupportError((e as Error).message);
    }
  }

  return {
    buildInfo,
    buildInfoLoading,
    buildInfoError,
    buildInfoCopied,
    supportIncludeDb,
    supportIncludeFullActions,
    supportIncludeSnapshots,
    supportRedactUrls,
    supportExporting,
    supportError,
    supportPath,
    supportDir,
    setSupportIncludeDb,
    setSupportIncludeFullActions,
    setSupportIncludeSnapshots,
    setSupportRedactUrls,
    refreshBuildInfo,
    copyBuildInfo,
    exportSupportBundle,
    openSupportFolder,
  };
}
