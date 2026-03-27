import { invokeCapability } from "./capabilityContracts.ts";
import {
  invokePluginContextActionCapability,
  invokePluginCommandCapability,
} from "./pluginCapabilityContracts.ts";

export type PluginActionResolutionInput = {
  action_id?: string;
  command_id?: string;
  command_ref?: string;
  capability_ref?: string;
  action?: string;
  target_url?: string;
  title?: string;
};

export type PluginActionResolutionPane = {
  pane_id: string;
  tab_id: string;
} | null;

export type PluginActionResolutionResult = {
  action?: string;
  target_url?: string;
  title?: string;
};

export async function resolvePluginAction(
  pluginId: string,
  item: PluginActionResolutionInput,
  pane?: PluginActionResolutionPane
): Promise<PluginActionResolutionResult> {
  let resolved: PluginActionResolutionResult = {
    action: item.action ?? "open_plugin_pane",
    target_url: item.target_url ?? "",
    title: item.title ?? "",
  };
  const actionId = item.action_id ?? "";
  const commandId = item.command_ref ?? item.command_id ?? "";
  if (actionId) {
    resolved = await invokePluginContextActionCapability<PluginActionResolutionResult>(
      pluginId,
      actionId,
      pane?.pane_id ?? null,
      pane?.tab_id ?? null
    );
  } else if (commandId) {
    resolved = await invokePluginCommandCapability<PluginActionResolutionResult>(
      pluginId,
      commandId,
      pane?.pane_id ?? null,
      pane?.tab_id ?? null
    );
  } else if (item.capability_ref) {
    resolved = await invokeCapability<PluginActionResolutionResult>(item.capability_ref, {
      pane_id: pane?.pane_id ?? null,
      tab_id: pane?.tab_id ?? null,
    });
  }
  return resolved;
}
