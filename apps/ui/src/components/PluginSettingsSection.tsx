import type { PluginManifestMeta, PluginTranslate } from "../routing/pluginRegistry";

type PluginSettingsSectionProps = {
  plugins: PluginManifestMeta[];
  pluginSettingsById: Record<string, Record<string, any>>;
  pluginWarning: string;
  onRefresh: () => void;
  onUpdateSetting: (pluginId: string, key: string, value: any) => void;
  translate: PluginTranslate;
};

export function PluginSettingsSection({
  plugins,
  pluginSettingsById,
  pluginWarning,
  onRefresh,
  onUpdateSetting,
  translate,
}: PluginSettingsSectionProps) {
  return (
    <div className="settings-stack">
      <div className="card">
        <div className="workspace-header">
          <div>Plugins</div>
          <div className="spacer" />
          <button onClick={onRefresh}>Refresh</button>
        </div>
        {pluginWarning ? (
          <div className="muted" style={{ marginTop: 8 }}>{pluginWarning}</div>
        ) : null}
        {plugins.length ? (
          <div className="template-list" style={{ marginTop: 12 }}>
            {plugins.map((plugin) => {
              const properties = plugin.settings?.fields ?? {};
              const values =
                pluginSettingsById[plugin.plugin_id] ?? plugin.settings_values ?? {};
              return (
                <div key={plugin.plugin_id} className="template-card">
                  <div className="template-title">{plugin.display_name || plugin.name}</div>
                  <div className="muted">{plugin.plugin_id} · v{plugin.version}</div>
                  <div className="template-meta">
                    Commands: {(plugin.commands ?? []).length} · Panes: {(plugin.panes ?? []).length} · Capabilities: {(plugin.capabilities ?? []).length}
                  </div>
                  {Object.entries(properties).map(([key, field]) => {
                    const value = values[key] ?? field.default ?? "";
                    if (field.type === "boolean") {
                      return (
                        <label key={`${plugin.plugin_id}-${key}`} className="checkbox" style={{ marginTop: 8 }}>
                          <input
                            type="checkbox"
                            checked={Boolean(value)}
                            onChange={(event) =>
                              void onUpdateSetting(plugin.plugin_id, key, event.target.checked)
                            }
                          />
                          <span>{key}</span>
                        </label>
                      );
                    }
                    if (field.type === "number" || field.type === "integer") {
                      return (
                        <label key={`${plugin.plugin_id}-${key}`} className="share-field" style={{ marginTop: 8 }}>
                          <span className="muted">{key}</span>
                          <input
                            type="number"
                            value={String(value)}
                            onChange={(event) => {
                              const raw = event.target.value;
                              const parsed =
                                field.type === "integer" ? parseInt(raw, 10) : parseFloat(raw);
                              if (Number.isFinite(parsed)) {
                                void onUpdateSetting(plugin.plugin_id, key, parsed);
                              }
                            }}
                          />
                        </label>
                      );
                    }
                    return (
                      <label key={`${plugin.plugin_id}-${key}`} className="share-field" style={{ marginTop: 8 }}>
                        <span className="muted">{key}</span>
                        <input
                          value={String(value)}
                          onChange={(event) =>
                            void onUpdateSetting(plugin.plugin_id, key, event.target.value)
                          }
                        />
                      </label>
                    );
                  })}
                </div>
              );
            })}
          </div>
        ) : (
          <div className="muted" style={{ marginTop: 8 }}>
            {translate("plugin.none_loaded", "No plugins loaded. Place plugin manifests under")}{" "}
            <span className="mono">plugins/</span>.
          </div>
        )}
      </div>
    </div>
  );
}
