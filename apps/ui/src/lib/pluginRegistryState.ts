import { useState } from "react";

import { formatDiscoveryWarnings } from "./discoveryContracts";
import {
  queryPluginRegistry,
  updatePluginSettingsCapability,
} from "./pluginCapabilityContracts";
import type { PluginManifestMeta } from "../routing/pluginRegistry";

type PluginSettingsResponse = {
  ok: boolean;
  plugin_id: string;
  schema_version: number;
  values?: Record<string, any>;
};

export function usePluginRegistryState() {
  const [plugins, setPlugins] = useState<PluginManifestMeta[]>([]);
  const [pluginSettingsById, setPluginSettingsById] =
    useState<Record<string, Record<string, any>>>({});
  const [pluginWarning, setPluginWarning] = useState<string>("");

  async function loadPluginRegistry() {
    try {
      const resp = await queryPluginRegistry<PluginManifestMeta>();
      const rows = Array.isArray(resp.items) ? resp.items : [];
      setPlugins(rows);
      const nextSettings: Record<string, Record<string, any>> = {};
      for (const plugin of rows) {
        if (!plugin?.plugin_id) continue;
        const values =
          plugin.settings_values && typeof plugin.settings_values === "object"
            ? plugin.settings_values
            : {};
        nextSettings[plugin.plugin_id] = values;
      }
      setPluginSettingsById(nextSettings);
      setPluginWarning(formatDiscoveryWarnings(resp.report));
    } catch (e) {
      setPlugins([]);
      setPluginSettingsById({});
      setPluginWarning((e as Error).message);
    }
  }

  async function updatePluginSetting(pluginId: string, key: string, value: any) {
    const prev = pluginSettingsById[pluginId] ?? {};
    setPluginSettingsById((current) => ({
      ...current,
      [pluginId]: {
        ...prev,
        [key]: value,
      },
    }));
    try {
      const resp = await updatePluginSettingsCapability<PluginSettingsResponse>(pluginId, {
        [key]: value,
      });
      if (resp.values && typeof resp.values === "object") {
        setPluginSettingsById((current) => ({
          ...current,
          [pluginId]: resp.values ?? {},
        }));
      }
      setPluginWarning("");
    } catch (e) {
      setPluginSettingsById((current) => ({
        ...current,
        [pluginId]: prev,
      }));
      setPluginWarning((e as Error).message);
    }
  }

  return {
    plugins,
    pluginSettingsById,
    pluginWarning,
    loadPluginRegistry,
    updatePluginSetting,
    setPluginWarning,
  };
}
