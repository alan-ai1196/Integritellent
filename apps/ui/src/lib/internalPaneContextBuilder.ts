import type { InternalPaneContext } from "../routing/internalPages";
import type { EnvironmentRow, WorkbenchWorkspace } from "./workbenchShell";

type BuildInternalPaneContextOptions = {
  paneId: string;
  tabId: string;
  route: Extract<InternalPaneContext["route"], { kind: "internal" }>;
  workspaces: WorkbenchWorkspace[];
  activeWorkspaceId: string;
  environments: EnvironmentRow[];
  paneEnvId: string;
  searchEngineUrlTemplate: string;
  searchEnginePresets: readonly string[];
  maxQueryChars: number;
  linkOpenMode: "child" | "here";
  uiLocale?: string;
  supportedLocales?: string[];
  settingsSchemaVersion?: number;
  dockMru: string[];
  onSwitchWorkspace: (workspaceId: string) => void;
  onCreateWorkspace: () => void;
  onCreateEnvironment: (name: string) => void;
  onSetDefaultEnvironment: (envId: string) => void;
  onDeleteEnvironment: (envId: string) => void;
  onBindPaneEnvironment: (paneId: string, envId: string) => void;
  onOpenUrlInEnvironment: (envId: string, targetUrl: string) => void;
  onExportShare: () => void;
  onImportShare: () => void;
  onUpdateSearchEngineTemplate: (value: string) => void;
  onUpdateMaxQueryChars: (value: number) => void;
  onUpdateLinkOpenMode: (value: "child" | "here") => void;
  onUpdateLocale: (value: string) => void;
  onSubmitNewtabQuery: (paneId: string, query: string) => void;
  onRunMruCommand: (commandId: string) => void;
  onOpenNewPaneInEnvironment: () => void;
};

export function buildInternalPaneContext(
  options: BuildInternalPaneContextOptions
): InternalPaneContext {
  return {
    paneId: options.paneId,
    tabId: options.tabId,
    route: options.route,
    workspaces: options.workspaces.map((workspace) => ({
      workspace_id: workspace.workspace_id,
      name: workspace.name,
      is_default: workspace.is_default,
    })),
    activeWorkspaceId: options.activeWorkspaceId,
    onSwitchWorkspace: options.onSwitchWorkspace,
    onCreateWorkspace: options.onCreateWorkspace,
    environments: options.environments.map((env) => ({
      env_id: env.env_id,
      name: env.name,
      is_default: env.is_default,
    })),
    paneEnvId: options.paneEnvId,
    onCreateEnvironment: options.onCreateEnvironment,
    onSetDefaultEnvironment: options.onSetDefaultEnvironment,
    onDeleteEnvironment: options.onDeleteEnvironment,
    onBindPaneEnvironment: options.onBindPaneEnvironment,
    onOpenUrlInEnvironment: options.onOpenUrlInEnvironment,
    onExportShare: options.onExportShare,
    onImportShare: options.onImportShare,
    uiSettings: {
      search_engine_url_template: options.searchEngineUrlTemplate,
      search_engine_presets: [...options.searchEnginePresets],
      max_query_chars: options.maxQueryChars,
      link_open_mode: options.linkOpenMode,
      locale: options.uiLocale,
      supported_locales: options.supportedLocales,
      settings_schema_version: options.settingsSchemaVersion,
    },
    newtab: {
      mru_commands: options.dockMru,
    },
    onUpdateSearchEngineTemplate: options.onUpdateSearchEngineTemplate,
    onUpdateMaxQueryChars: options.onUpdateMaxQueryChars,
    onUpdateLinkOpenMode: options.onUpdateLinkOpenMode,
    onUpdateLocale: options.onUpdateLocale,
    onSubmitNewtabQuery: options.onSubmitNewtabQuery,
    onRunMruCommand: options.onRunMruCommand,
    onOpenNewPaneInEnvironment: options.onOpenNewPaneInEnvironment,
  };
}
