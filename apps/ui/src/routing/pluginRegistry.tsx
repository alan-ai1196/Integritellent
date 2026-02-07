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

export type PluginCommandMeta = {
  id: string;
  label: string;
  match_text?: string;
  action?: string;
  target_url?: string;
};

export type PluginPaneMeta = {
  route: string;
  title?: string;
};

export type PluginMenuItemMeta = {
  id: string;
  label: string;
  action?: string;
  target_url?: string;
};

export type PluginSettingFieldMeta = {
  type: string;
  default?: any;
};

export type PluginManifestMeta = {
  plugin_id: string;
  name: string;
  version: string;
  commands?: PluginCommandMeta[];
  panes?: PluginPaneMeta[];
  context_menu?: PluginMenuItemMeta[];
  toolbar?: PluginMenuItemMeta[];
  settings_schema?: {
    version?: number;
    properties?: Record<string, PluginSettingFieldMeta>;
  };
  settings?: Record<string, any>;
};

export type PluginRenderCatalog = Record<string, PluginManifestMeta>;
export type PluginTranslate = (key: string, fallback?: string) => string;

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

export function registerPluginPane(pluginId: string, render: PluginPaneRenderer) {
  registry.register(pluginId, render);
}

export function buildPluginPaneUrl(pluginId: string, route?: string): string {
  const normalizedRoute = (route ?? "home").replace(/^\/+/, "");
  return `plugin://${pluginId}/${normalizedRoute}`;
}

function resolvePaneTitle(
  manifest: PluginManifestMeta | undefined,
  routePath: string[]
): string {
  if (!manifest) return "Plugin Pane";
  const route = routePath.join("/") || "home";
  const pane = (manifest.panes ?? []).find((row) => row.route === route);
  if (pane?.title) return pane.title;
  return manifest.name || manifest.plugin_id;
}

export function renderPluginPane(
  context: PluginPaneContext,
  catalog?: PluginRenderCatalog,
  translate?: PluginTranslate
): React.ReactNode {
  const t = translate ?? ((_: string, fallback?: string) => fallback ?? "");
  const registration = registry.get(context.route.pluginId);
  if (!registration) {
    const manifest = catalog?.[context.route.pluginId];
    if (manifest) {
      const settings = manifest.settings ?? {};
      const title = resolvePaneTitle(manifest, context.route.route);
      return (
        <div className="internal-pane">
          <div className="internal-pane-title">{title}</div>
          <div className="internal-pane-body">
            <div className="muted">{t("plugin.pane.route_label", "plugin:// route")}</div>
            <code>{context.route.normalized}</code>
            <div style={{ marginTop: 10 }}>
              <div className="muted">{t("plugin.pane.plugin_label", "Plugin")}</div>
              <div>{manifest.name} ({manifest.version})</div>
            </div>
            <div style={{ marginTop: 10 }}>
              <div className="muted">{t("plugin.pane.settings_label", "Settings")}</div>
              <pre className="mono" style={{ whiteSpace: "pre-wrap", marginTop: 6 }}>
                {JSON.stringify(settings, null, 2)}
              </pre>
            </div>
          </div>
        </div>
      );
    }
    return (
      <div className="internal-pane">
        <div className="internal-pane-title">
          {t("plugin.not_found.title", "Plugin Not Found")}
        </div>
        <div className="internal-pane-body">
          <div className="muted">{t("plugin.not_found.body", "No pane renderer registered for:")}</div>
          <code>{context.route.pluginId}</code>
        </div>
      </div>
    );
  }
  return registration.render(context);
}
