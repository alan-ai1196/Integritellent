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
  command_id: string;
  plugin_id?: string;
  title: string;
  description?: string;
  category?: string;
  args_schema_ref?: string;
  result_schema_ref?: string;
  run_mode?: string;
  required_permissions?: string[];
  audit_level?: string;
  policy_tags?: string[];
  command_kind?: string;
  target_ref?: string;
  side_effect_profile?: string[];
  storage_profile?: Record<string, any>;
  visibility_rules?: string[];
  match_text?: string;
  action?: string;
  target_url?: string;
  source_manifest_ref?: string | null;
};

export type PluginPaneMeta = {
  route: string;
  title?: string;
  description?: string;
  ui_surface_type?: string;
  required_permissions?: string[];
  capability_refs?: string[];
};

export type PluginContextActionMeta = {
  action_id: string;
  plugin_id?: string;
  surface: string;
  title: string;
  description?: string;
  when?: string;
  required_context?: string;
  command_ref?: string;
  capability_ref?: string;
  required_permissions?: string[];
  audit_level?: string;
  policy_tags?: string[];
  side_effect_profile?: string[];
  storage_profile?: Record<string, any>;
  visibility_rules?: string[];
  action?: string;
  target_ref?: string;
  target_url?: string;
  source_manifest_ref?: string | null;
};

export type PluginSettingFieldMeta = {
  type: string;
  default?: any;
  ui_hints?: Record<string, any>;
};

export type PluginPolicyDecisionMeta = {
  allow: boolean;
  denial_reasons?: string[];
  required_confirmations?: string[];
  effective_permissions?: string[];
  audit_mode?: string;
  storage_grant?: Record<string, any>;
  resolved_capability_refs?: string[];
  policy_refs_used?: string[];
};

export type PluginPolicyCountMeta = {
  visible_count?: number;
  hidden_count?: number;
};

export type PluginPolicySummaryMeta = {
  commands?: PluginPolicyCountMeta;
  context_actions?: PluginPolicyCountMeta;
  capabilities?: PluginPolicyCountMeta;
  settings_read?: PluginPolicyDecisionMeta;
};

export type PluginManifestMeta = {
  manifest_version?: string;
  plugin_id: string;
  name: string;
  version: string;
  display_name?: string;
  description?: string;
  permissions?: string[];
  commands?: PluginCommandMeta[];
  panes?: PluginPaneMeta[];
  context_actions?: PluginContextActionMeta[];
  capabilities?: Array<{
    capability_id: string;
    provider_kind?: string;
    provider_id?: string;
    display_name: string;
    description?: string;
    category?: string;
    required_permissions?: string[];
    audit_level?: string;
    policy_tags?: string[];
    capability_refs?: string[];
    storage_profile?: Record<string, any>;
    source_manifest_ref?: string | null;
    source_builtin_metadata_ref?: string | null;
  }>;
  settings?: {
    settings_id?: string;
    plugin_id?: string;
    schema_version?: number;
    fields?: Record<string, PluginSettingFieldMeta>;
    defaults?: Record<string, any>;
    scopes_supported?: string[];
    sensitive_fields?: string[];
    required_permissions_read?: string[];
    required_permissions_write?: string[];
    audit_level_read?: string;
    audit_level_write?: string;
    storage_profile?: Record<string, any>;
    export_policy?: string;
    policy_tags?: string[];
  };
  settings_values?: Record<string, any>;
  policy_summary?: PluginPolicySummaryMeta;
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
  return manifest.display_name || manifest.name || manifest.plugin_id;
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
      const settings = manifest.settings_values ?? {};
      const title = resolvePaneTitle(manifest, context.route.route);
      return (
        <div className="internal-pane">
          <div className="internal-pane-title">{title}</div>
          <div className="internal-pane-body">
            <div className="muted">{t("plugin.pane.route_label", "plugin:// route")}</div>
            <code>{context.route.normalized}</code>
            <div style={{ marginTop: 10 }}>
              <div className="muted">{t("plugin.pane.plugin_label", "Plugin")}</div>
              <div>{manifest.display_name || manifest.name} ({manifest.version})</div>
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
