import { invokeCapability, queryCapability } from "./capabilityContracts.ts";

export async function queryPluginRegistry<TResult>(): Promise<TResult> {
  return queryCapability<TResult>("builtin.plugin.registry.query");
}

export async function updatePluginSettingsCapability<TResult>(
  pluginId: string,
  values: Record<string, any>
): Promise<TResult> {
  return invokeCapability<TResult>("builtin.plugin.settings.update", {
    plugin_id: pluginId,
    values,
  });
}

export async function invokePluginCommandCapability<TResult>(
  pluginId: string,
  commandId: string,
  paneId?: string | null,
  tabId?: string | null
): Promise<TResult> {
  return invokeCapability<TResult>("builtin.plugin.command.invoke", {
    plugin_id: pluginId,
    command_id: commandId,
    pane_id: paneId ?? null,
    tab_id: tabId ?? null,
  });
}
