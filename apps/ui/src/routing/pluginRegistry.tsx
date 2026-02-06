import React from "react";

import type { PaneRoute } from "./paneUrl";

export type PluginPaneContext = {
  paneId: string;
  tabId: string;
  route: Extract<PaneRoute, { kind: "plugin" }>;
};

type PluginPaneRenderer = (context: PluginPaneContext) => React.ReactNode;

type PluginPaneRegistration = {
  pluginId: string;
  render: PluginPaneRenderer;
};

class PluginPaneRegistry {
  private readonly panes = new Map<string, PluginPaneRegistration>();

  register(pluginId: string, render: PluginPaneRenderer) {
    this.panes.set(pluginId, { pluginId, render });
  }

  get(pluginId: string): PluginPaneRegistration | undefined {
    return this.panes.get(pluginId);
  }
}

const registry = new PluginPaneRegistry();

registry.register("com.integritellent.sample", ({ route }) => (
  <div className="internal-pane">
    <div className="internal-pane-title">Sample Plugin Pane</div>
    <div className="internal-pane-body">
      <div className="muted">plugin:// route</div>
      <code>{route.normalized}</code>
    </div>
  </div>
));

export function registerPluginPane(pluginId: string, render: PluginPaneRenderer) {
  registry.register(pluginId, render);
}

export function renderPluginPane(context: PluginPaneContext): React.ReactNode {
  const registration = registry.get(context.route.pluginId);
  if (!registration) {
    return (
      <div className="internal-pane">
        <div className="internal-pane-title">Plugin Not Found</div>
        <div className="internal-pane-body">
          <div className="muted">No pane renderer registered for:</div>
          <code>{context.route.pluginId}</code>
        </div>
      </div>
    );
  }
  return registration.render(context);
}

