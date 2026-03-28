import type {
  PluginCommandMeta,
  PluginContextActionMeta,
  PluginManifestMeta,
  PluginRenderCatalog,
} from "../routing/pluginRegistry";

export type PluginSurfaceActionItem = {
  pluginId: string;
  pluginName: string;
  item: PluginContextActionMeta;
};

export type PluginDockCommandSpec = {
  pluginId: string;
  pluginName: string;
  command: PluginCommandMeta;
};

export function buildPluginCatalog(
  plugins: PluginManifestMeta[],
  pluginSettingsById: Record<string, Record<string, any>>
): PluginRenderCatalog {
  const catalog: PluginRenderCatalog = {};
  for (const plugin of plugins) {
    if (!plugin?.plugin_id) continue;
    catalog[plugin.plugin_id] = {
      ...plugin,
      settings_values: pluginSettingsById[plugin.plugin_id] ?? plugin.settings_values ?? {},
    };
  }
  return catalog;
}

export function buildPluginToolbarItems(
  plugins: PluginManifestMeta[]
): PluginSurfaceActionItem[] {
  return plugins.flatMap((plugin) =>
    (plugin.context_actions ?? [])
      .filter((item) => item.surface === "toolbar")
      .map((item) => ({
        pluginId: plugin.plugin_id,
        pluginName: plugin.name,
        item,
      }))
  );
}

export function buildPluginContextItems(
  plugins: PluginManifestMeta[]
): PluginSurfaceActionItem[] {
  return plugins.flatMap((plugin) =>
    (plugin.context_actions ?? [])
      .filter((item) => item.surface === "pane_context")
      .map((item) => ({
        pluginId: plugin.plugin_id,
        pluginName: plugin.name,
        item,
      }))
  );
}

export function buildPluginDockCommandSpecs(
  plugins: PluginManifestMeta[]
): PluginDockCommandSpec[] {
  return plugins.flatMap((plugin) =>
    (plugin.commands ?? []).map((command) => ({
      pluginId: plugin.plugin_id,
      pluginName: plugin.display_name || plugin.name,
      command,
    }))
  );
}
