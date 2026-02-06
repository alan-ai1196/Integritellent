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

