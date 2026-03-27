import { unwrapDiscoveryResult, type DiscoveryResult } from "./discoveryContracts.ts";
import { invokeCapability, queryCapability } from "./capabilityContracts.ts";

export async function queryPluginRegistry<TItem>(): Promise<DiscoveryResult<TItem>> {
  const payload = await queryCapability<any>("builtin.plugin.registry.query");
  try {
    return unwrapDiscoveryResult<TItem>({
      ok: true,
      items: payload?.items,
      report: payload?.report,
    });
  } catch {
    throw new Error("builtin.plugin.registry.query failed");
  }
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

export async function invokePluginContextActionCapability<TResult>(
  pluginId: string,
  actionId: string,
  paneId?: string | null,
  tabId?: string | null
): Promise<TResult> {
  return invokeCapability<TResult>("builtin.plugin.context_action.invoke", {
    plugin_id: pluginId,
    action_id: actionId,
    pane_id: paneId ?? null,
    tab_id: tabId ?? null,
  });
}
