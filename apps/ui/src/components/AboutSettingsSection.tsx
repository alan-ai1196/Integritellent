import type { RenderBackend } from "../lib/uiSettingsState";
import type { PluginTranslate } from "../routing/pluginRegistry";

type AboutRow = {
  label: string;
  value?: string;
};

type AboutSettingsSectionProps = {
  aboutRows: AboutRow[];
  buildInfoError: string;
  buildInfoLoading: boolean;
  portableUiLeakage: boolean;
  renderEffective: string;
  renderBackend: RenderBackend;
  renderRestartNeeded: boolean;
  uiLocale: string;
  supportedLocales: string[];
  localeRestartNeeded: boolean;
  buildInfoCopied: string;
  onRefresh: () => void;
  onCopy: () => void;
  updateRenderBackend: (value: RenderBackend) => void;
  updateLocaleSetting: (value: string) => void;
  translate: PluginTranslate;
};

export function AboutSettingsSection({
  aboutRows,
  buildInfoError,
  buildInfoLoading,
  portableUiLeakage,
  renderEffective,
  renderBackend,
  renderRestartNeeded,
  uiLocale,
  supportedLocales,
  localeRestartNeeded,
  buildInfoCopied,
  onRefresh,
  onCopy,
  updateRenderBackend,
  updateLocaleSetting,
  translate,
}: AboutSettingsSectionProps) {
  return (
    <div className="card">
      <div className="workspace-header">
        <div>About</div>
        <div className="spacer" />
        <button onClick={onRefresh} disabled={buildInfoLoading}>
          Refresh
        </button>
      </div>
      {buildInfoError ? <div className="error-text">{buildInfoError}</div> : null}
      {buildInfoLoading ? <div className="muted">loading...</div> : null}
      {portableUiLeakage ? (
        <div className="warning-banner">
          <div className="warning-title">Portable UI leakage detected</div>
          <div>
            This portable build resolved the UI from a repo/dev path. Packaging
            should fail if this persists.
          </div>
        </div>
      ) : null}
      {aboutRows.length ? (
        <div className="about-table">
          {aboutRows.map((row) => (
            <div key={row.label} className="about-row">
              <span className="muted">{row.label}</span>
              <span className="mono about-value">{row.value || "-"}</span>
            </div>
          ))}

          <div className="about-row">
            <span className="muted">Render</span>
            <span
              className="about-value"
              style={{
                display: "flex",
                justifyContent: "flex-end",
                alignItems: "center",
                gap: 10,
                flexWrap: "wrap",
              }}
            >
              <span className="mono" title="Effective backend for this run">
                {renderEffective || "-"}
              </span>

              <select
                value={renderBackend}
                onChange={(e) => void updateRenderBackend(e.target.value as RenderBackend)}
                title="Preferred backend (takes effect after restart)"
                style={{ width: 220 }}
              >
                <option value="auto">auto</option>
                <option value="d3d11on12">d3d11on12</option>
                <option value="gl">gl</option>
                <option value="d3d11">d3d11</option>
              </select>

              <span className="muted" style={{ whiteSpace: "nowrap" }}>
                {renderRestartNeeded ? "Saved. Restart to apply." : "Restart required"}
              </span>
            </span>
          </div>
          <div className="about-row">
            <span className="muted">
              {translate("settings.locale.label", "Language")}
            </span>
            <span
              className="about-value"
              style={{
                display: "flex",
                justifyContent: "flex-end",
                alignItems: "center",
                gap: 10,
                flexWrap: "wrap",
              }}
            >
              <select
                value={uiLocale}
                onChange={(e) => void updateLocaleSetting(e.target.value)}
                title={translate(
                  "settings.locale.description",
                  "UI language (requires restart)"
                )}
                style={{ width: 220 }}
              >
                {supportedLocales.map((locale) => (
                  <option key={locale} value={locale}>
                    {locale}
                  </option>
                ))}
              </select>
              <span className="muted" style={{ whiteSpace: "nowrap" }}>
                {localeRestartNeeded
                  ? translate(
                    "settings.locale.restart_required",
                    "Saved. Restart to apply."
                  )
                  : translate("settings.locale.restart_hint", "Restart required")}
              </span>
            </span>
          </div>
        </div>
      ) : null}

      <div className="about-actions">
        <button onClick={onCopy} disabled={!aboutRows.length}>
          Copy Info
        </button>
        {buildInfoCopied ? <span className="muted">{buildInfoCopied}</span> : null}
      </div>
    </div>
  );
}
