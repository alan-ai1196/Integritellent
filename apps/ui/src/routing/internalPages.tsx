import React from "react";

import type { PaneRoute } from "./paneUrl";

type InternalRoute = Extract<PaneRoute, { kind: "internal" }>;

type WorkspaceSummary = {
  workspace_id: string;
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
  uiSettings?: {
    search_engine_url_template: string;
    search_engine_presets: string[];
    max_query_chars: number;
    link_open_mode: "child" | "here";
  };
  onUpdateSearchEngineTemplate?: (value: string) => void;
  onUpdateMaxQueryChars?: (value: number) => void;
  onUpdateLinkOpenMode?: (value: "child" | "here") => void;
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
      </div>
    </div>
  );
}

registerInternalPage("settings", (context) => <InternalSettingsPane context={context} />);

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
