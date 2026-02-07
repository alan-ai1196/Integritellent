import React from "react";

import type { PaneRoute } from "./paneUrl";

type InternalRoute = Extract<PaneRoute, { kind: "internal" }>;

type WorkspaceSummary = {
  workspace_id: string;
  name: string;
  is_default: boolean;
};

type EnvironmentSummary = {
  env_id: string;
  name: string;
  is_default: boolean;
};

export type InternalPaneContext = {
  paneId: string;
  tabId: string;
  route: InternalRoute;
  workspaces: WorkspaceSummary[];
  activeWorkspaceId: string;
  onSwitchWorkspace: (workspaceId: string) => void;
  onCreateWorkspace: () => void;
  environments?: EnvironmentSummary[];
  paneEnvId?: string | null;
  onCreateEnvironment?: (name: string) => void;
  onSetDefaultEnvironment?: (envId: string) => void;
  onDeleteEnvironment?: (envId: string) => void;
  onBindPaneEnvironment?: (paneId: string, envId: string) => void;
  onOpenUrlInEnvironment?: (envId: string, targetUrl: string) => void;
  onExportShare?: () => void;
  onImportShare?: () => void;
  uiSettings?: {
    search_engine_url_template: string;
    search_engine_presets: string[];
    max_query_chars: number;
    link_open_mode: "child" | "here";
    locale?: string;
    supported_locales?: string[];
    settings_schema_version?: number;
  };
  onUpdateSearchEngineTemplate?: (value: string) => void;
  onUpdateMaxQueryChars?: (value: number) => void;
  onUpdateLinkOpenMode?: (value: "child" | "here") => void;
  onUpdateLocale?: (value: string) => void;
  newtab?: {
    mru_commands: string[];
  };
  onSubmitNewtabQuery?: (paneId: string, query: string) => void;
  onRunMruCommand?: (commandId: string) => void;
  onOpenNewPaneInEnvironment?: () => void;
};

type InternalPaneRenderer = (context: InternalPaneContext) => React.ReactNode;

const pageRegistry = new Map<string, InternalPaneRenderer>();

export function registerInternalPage(page: string, renderer: InternalPaneRenderer) {
  pageRegistry.set(page, renderer);
}

registerInternalPage("workspace-manager", (context) => (
  <div className="internal-pane">
    <div className="internal-pane-title">Workspace Manager</div>
    <div className="internal-pane-body">
      <div className="muted">app://workspace-manager</div>
      <div className="internal-pane-list">
        {context.workspaces.length ? (
          context.workspaces.map((workspace) => (
            <button
              key={workspace.workspace_id}
              className={`internal-pane-list-item ${
                workspace.workspace_id === context.activeWorkspaceId ? "active" : ""
              }`}
              onClick={() => context.onSwitchWorkspace(workspace.workspace_id)}
            >
              <span>{workspace.name}</span>
              {workspace.is_default ? <span className="tag">default</span> : null}
            </button>
          ))
        ) : (
          <div className="muted">No workspace yet.</div>
        )}
      </div>
      <button className="button primary" onClick={() => context.onCreateWorkspace()}>
        Create Workspace
      </button>
    </div>
  </div>
));

function InternalSettingsPane({ context }: { context: InternalPaneContext }) {
  const defaults = context.uiSettings;
  const [templateDraft, setTemplateDraft] = React.useState(
    defaults?.search_engine_url_template || ""
  );
  const [maxCharsDraft, setMaxCharsDraft] = React.useState(
    String(defaults?.max_query_chars || 512)
  );

  React.useEffect(() => {
    setTemplateDraft(defaults?.search_engine_url_template || "");
    setMaxCharsDraft(String(defaults?.max_query_chars || 512));
  }, [defaults?.search_engine_url_template, defaults?.max_query_chars]);

  const presets = defaults?.search_engine_presets ?? [];
  const linkMode = defaults?.link_open_mode ?? "child";
  const locale = defaults?.locale ?? "en-US";
  const supportedLocales =
    defaults?.supported_locales && defaults.supported_locales.length
      ? defaults.supported_locales
      : ["en-US"];
  const schemaVersion =
    typeof defaults?.settings_schema_version === "number"
      ? String(defaults.settings_schema_version)
      : "-";

  return (
    <div className="internal-pane">
      <div className="internal-pane-title">Settings</div>
      <div className="internal-pane-body">
        <div className="muted">app://settings</div>
        <label className="field-row">
          <span>Search URL template</span>
          <input
            value={templateDraft}
            onChange={(event) => setTemplateDraft(event.target.value)}
            onBlur={() => context.onUpdateSearchEngineTemplate?.(templateDraft)}
            placeholder="https://www.bing.com/search?q={query}"
            spellCheck={false}
          />
        </label>
        {presets.length ? (
          <label className="field-row">
            <span>Preset</span>
            <select
              value={templateDraft}
              onChange={(event) => {
                const next = event.target.value;
                setTemplateDraft(next);
                context.onUpdateSearchEngineTemplate?.(next);
              }}
            >
              {presets.map((preset) => (
                <option key={preset} value={preset}>
                  {preset}
                </option>
              ))}
            </select>
          </label>
        ) : null}
        <label className="field-row">
          <span>Dock query cap</span>
          <input
            value={maxCharsDraft}
            onChange={(event) => setMaxCharsDraft(event.target.value)}
            onBlur={() => {
              const parsed = Number.parseInt(maxCharsDraft, 10);
              if (Number.isFinite(parsed)) {
                context.onUpdateMaxQueryChars?.(parsed);
              }
            }}
            placeholder="512"
            spellCheck={false}
          />
        </label>
        <label className="field-row">
          <span>Default link open mode</span>
          <select
            value={linkMode}
            onChange={(event) => {
              const next = event.target.value === "here" ? "here" : "child";
              context.onUpdateLinkOpenMode?.(next);
            }}
          >
            <option value="child">Open Child Pane</option>
            <option value="here">Open Here</option>
          </select>
        </label>
        <label className="field-row">
          <span>Language</span>
          <select
            value={locale}
            onChange={(event) => context.onUpdateLocale?.(event.target.value)}
          >
            {supportedLocales.map((entry) => (
              <option key={entry} value={entry}>
                {entry}
              </option>
            ))}
          </select>
        </label>
        <div className="muted">Restart required after language changes.</div>
        <div className="muted">Settings schema version: {schemaVersion}</div>
      </div>
    </div>
  );
}

registerInternalPage("settings", (context) => <InternalSettingsPane context={context} />);

function InternalNewtabPane({ context }: { context: InternalPaneContext }) {
  const [query, setQuery] = React.useState("");
  const inputRef = React.useRef<HTMLInputElement | null>(null);
  const mru = context.newtab?.mru_commands ?? [];

  React.useEffect(() => {
    if (!inputRef.current) return;
    inputRef.current.focus();
    inputRef.current.select();
  }, [context.paneId]);

  return (
    <div className="internal-pane">
      <div className="internal-pane-title">New Pane</div>
      <div className="internal-pane-body">
        <div className="muted">app://newtab</div>
        <div className="muted" style={{ marginTop: 4 }}>
          Type URL, command prefix, or search query.
        </div>
        <form
          style={{ marginTop: 10 }}
          onSubmit={(event) => {
            event.preventDefault();
            const trimmed = query.trim();
            if (!trimmed) return;
            context.onSubmitNewtabQuery?.(context.paneId, trimmed);
          }}
        >
          <input
            ref={inputRef}
            value={query}
            onChange={(event) => setQuery(event.target.value)}
            placeholder="Open URL, run command, or search"
            spellCheck={false}
            autoFocus
          />
        </form>
        <div style={{ marginTop: 10, display: "flex", gap: 8, flexWrap: "wrap" }}>
          <button onClick={() => context.onOpenNewPaneInEnvironment?.()}>
            New Pane in Environment...
          </button>
        </div>
        {mru.length ? (
          <div style={{ marginTop: 12 }}>
            <div className="muted" style={{ marginBottom: 6 }}>
              Recent commands
            </div>
            <div style={{ display: "flex", gap: 6, flexWrap: "wrap" }}>
              {mru.slice(0, 8).map((commandId) => (
                <button
                  key={commandId}
                  className="mono"
                  onClick={() => context.onRunMruCommand?.(commandId)}
                >
                  {commandId}
                </button>
              ))}
            </div>
          </div>
        ) : null}
      </div>
    </div>
  );
}

registerInternalPage("newtab", (context) => <InternalNewtabPane context={context} />);

function InternalEnvSelectPane({ context }: { context: InternalPaneContext }) {
  const [newEnvName, setNewEnvName] = React.useState("");
  const targetUrl = context.route.query.get("target") || "";
  const environments = context.environments ?? [];

  return (
    <div className="internal-pane">
      <div className="internal-pane-title">Environment Picker</div>
      <div className="internal-pane-body">
        <div className="muted">app://env/select</div>
        {targetUrl ? (
          <div className="muted">
            Target URL: <code>{targetUrl}</code>
          </div>
        ) : null}
        <div className="internal-pane-list">
          {environments.length ? (
            environments.map((env) => {
              const active = context.paneEnvId === env.env_id;
              return (
                <div
                  key={env.env_id}
                  className={`internal-pane-list-item ${active ? "active" : ""}`}
                >
                  <span>{env.name}</span>
                  <div style={{ display: "flex", gap: 6 }}>
                    <button
                      onClick={() => context.onBindPaneEnvironment?.(context.paneId, env.env_id)}
                    >
                      Use Here
                    </button>
                    {targetUrl ? (
                      <button
                        onClick={() => context.onOpenUrlInEnvironment?.(env.env_id, targetUrl)}
                      >
                        Open Target
                      </button>
                    ) : null}
                    <button onClick={() => context.onSetDefaultEnvironment?.(env.env_id)}>
                      {env.is_default ? "Default" : "Set Default"}
                    </button>
                  </div>
                </div>
              );
            })
          ) : (
            <div className="muted">No environment yet.</div>
          )}
        </div>
        <div className="field-row">
          <span>New environment</span>
          <input
            value={newEnvName}
            onChange={(event) => setNewEnvName(event.target.value)}
            placeholder="Name"
          />
          <button
            onClick={() => {
              if (!newEnvName.trim()) return;
              context.onCreateEnvironment?.(newEnvName.trim());
              setNewEnvName("");
            }}
          >
            Create
          </button>
        </div>
      </div>
    </div>
  );
}

function InternalEnvManagerPane({ context }: { context: InternalPaneContext }) {
  const [newEnvName, setNewEnvName] = React.useState("");
  const environments = context.environments ?? [];

  return (
    <div className="internal-pane">
      <div className="internal-pane-title">Environment Manager</div>
      <div className="internal-pane-body">
        <div className="muted">app://env/manager</div>
        <div className="internal-pane-list">
          {environments.length ? (
            environments.map((env) => (
              <div
                key={env.env_id}
                className={`internal-pane-list-item ${env.env_id === context.paneEnvId ? "active" : ""}`}
              >
                <span>{env.name}</span>
                <div style={{ display: "flex", gap: 6 }}>
                  <button onClick={() => context.onSetDefaultEnvironment?.(env.env_id)}>
                    {env.is_default ? "Default" : "Set Default"}
                  </button>
                  <button onClick={() => context.onDeleteEnvironment?.(env.env_id)}>
                    Delete
                  </button>
                </div>
              </div>
            ))
          ) : (
            <div className="muted">No environment yet.</div>
          )}
        </div>
        <div className="field-row">
          <span>New environment</span>
          <input
            value={newEnvName}
            onChange={(event) => setNewEnvName(event.target.value)}
            placeholder="Name"
          />
          <button
            onClick={() => {
              if (!newEnvName.trim()) return;
              context.onCreateEnvironment?.(newEnvName.trim());
              setNewEnvName("");
            }}
          >
            Create
          </button>
        </div>
        <div style={{ display: "flex", gap: 8 }}>
          <button onClick={() => context.onExportShare?.()}>Export Share...</button>
          <button onClick={() => context.onImportShare?.()}>Import Share...</button>
        </div>
      </div>
    </div>
  );
}

registerInternalPage("env", (context) => {
  if (context.route.path[0] === "select") {
    return <InternalEnvSelectPane context={context} />;
  }
  if (context.route.path[0] === "manager") {
    return <InternalEnvManagerPane context={context} />;
  }
  return (
    <div className="internal-pane">
      <div className="internal-pane-title">Environment</div>
      <div className="internal-pane-body">
        <div className="muted">Unknown env route.</div>
      </div>
    </div>
  );
});

export function renderInternalPane(context: InternalPaneContext): React.ReactNode {
  const renderer = pageRegistry.get(context.route.page);
  if (!renderer) {
    return (
      <div className="internal-pane">
        <div className="internal-pane-title">Internal Page Not Found</div>
        <div className="internal-pane-body">
          <div className="muted">No internal renderer registered for:</div>
          <code>{context.route.page}</code>
        </div>
      </div>
    );
  }
  return renderer(context);
}
