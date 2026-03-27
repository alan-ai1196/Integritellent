type DeveloperSettingsSectionProps = {
  effectiveDeveloperMode: boolean;
  developerModeForced: boolean;
  offlineCacheMaxMbDraft: string;
  url: string;
  safeOverride: boolean;
  logFilter: string;
  logsJson: string;
  snapshotJson: string;
  interactablesJson: string;
  setOfflineCacheMaxMbDraft: (value: string) => void;
  updateOfflineCacheMaxMb: (value: number) => void;
  updateDeveloperMode: (value: boolean) => void;
  setUrl: (value: string) => void;
  openUrl: (value: string) => void;
  setDiagnosticsSafeModeOverride: (enabled: boolean) => Promise<{ enabled?: boolean }>;
  setSafeOverride: (value: boolean) => void;
  setLogFilter: (value: string) => void;
  getDiagnosticsSnapshot: () => Promise<any>;
  setSnapshotJson: (value: string) => void;
  listDiagnosticsInteractables: () => Promise<any>;
  setInteractablesJson: (value: string) => void;
};

export function DeveloperSettingsSection({
  effectiveDeveloperMode,
  developerModeForced,
  offlineCacheMaxMbDraft,
  url,
  safeOverride,
  logFilter,
  logsJson,
  snapshotJson,
  interactablesJson,
  setOfflineCacheMaxMbDraft,
  updateOfflineCacheMaxMb,
  updateDeveloperMode,
  setUrl,
  openUrl,
  setDiagnosticsSafeModeOverride,
  setSafeOverride,
  setLogFilter,
  getDiagnosticsSnapshot,
  setSnapshotJson,
  listDiagnosticsInteractables,
  setInteractablesJson,
}: DeveloperSettingsSectionProps) {
  return (
    <div className="settings-stack">
      <div className="card">
        <div className="workspace-header">
          <div>Developer mode</div>
          <div className="spacer" />
          {developerModeForced ? (
            <span className="muted">--dev-ui</span>
          ) : null}
        </div>
        <div className="muted" style={{ marginTop: 6 }}>
          Enable developer tools and diagnostics panels.
        </div>
        <label className="checkbox" style={{ marginTop: 12 }}>
          <input
            type="checkbox"
            checked={effectiveDeveloperMode}
            onChange={(e) => void updateDeveloperMode(e.target.checked)}
            disabled={developerModeForced}
          />
          <span>Developer Mode</span>
        </label>
        {developerModeForced ? (
          <div className="muted" style={{ marginTop: 6 }}>
            Forced via <span className="mono">--dev-ui</span>.
          </div>
        ) : null}
      </div>
      {effectiveDeveloperMode ? (
        <>
          <div className="card">
            <div className="workspace-header">
              <div>Offline cache</div>
            </div>
            <div className="muted" style={{ marginTop: 6 }}>
              Max MHTML size in MB. Larger pages store screenshots only.
            </div>
            <div className="field-row" style={{ marginTop: 10 }}>
              <input
                type="number"
                min={1}
                value={offlineCacheMaxMbDraft}
                onChange={(e) => setOfflineCacheMaxMbDraft(e.target.value)}
              />
              <button
                onClick={() => {
                  const parsed = parseInt(offlineCacheMaxMbDraft, 10);
                  if (Number.isFinite(parsed)) {
                    void updateOfflineCacheMaxMb(parsed);
                  }
                }}
              >
                Apply
              </button>
            </div>
          </div>
          <div className="card">
            <div className="workspace-header">
              <div>Developer controls</div>
              <div className="spacer" />
              {developerModeForced ? (
                <span className="muted">--dev-ui</span>
              ) : null}
            </div>
            <div className="dev-actions">
              <label className="field">
                <span className="muted">Open URL</span>
                <div className="field-row">
                  <input
                    value={url}
                    onChange={(e) => setUrl(e.target.value)}
                    placeholder="https://example.com"
                  />
                  <button onClick={() => openUrl(url)} disabled={!url.trim()}>
                    Open URL
                  </button>
                </div>
              </label>
              <div className="dev-buttons">
                <button
                  onClick={async () => {
                    const next = !safeOverride;
                    const resp = await setDiagnosticsSafeModeOverride(next);
                    setSafeOverride(resp.enabled ?? next);
                  }}
                >
                  SAFE override: {safeOverride ? "ON" : "OFF"}
                </button>
              </div>
            </div>
          </div>
          <div className="card">
            <div style={{ display: "flex", gap: 8, alignItems: "center" }}>
              <div>ActionLog tail</div>
              <input
                style={{ flex: 1 }}
                value={logFilter}
                onChange={(e) => setLogFilter(e.target.value)}
                placeholder="filter substring (optional)"
              />
            </div>
            {logsJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {logsJson}
              </pre>
            ) : (
              <div className="muted" style={{ marginTop: 6 }}>
                waiting...
              </div>
            )}
          </div>
          <div className="card">
            <div className="workspace-header">
              <div>WebPanel snapshot</div>
            </div>
            <div
              style={{ display: "flex", gap: 8, marginTop: 10, flexWrap: "wrap" }}
            >
              <button
                onClick={async () => {
                  const r = await getDiagnosticsSnapshot();
                  setSnapshotJson(JSON.stringify(r, null, 2));
                }}
              >
                getSnapshot
              </button>
              <button
                onClick={async () => {
                  const r = await listDiagnosticsInteractables();
                  setInteractablesJson(JSON.stringify(r, null, 2));
                }}
              >
                listInteractables
              </button>
            </div>
            {snapshotJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {snapshotJson}
              </pre>
            ) : null}
            {interactablesJson ? (
              <pre className="mono" style={{ marginTop: 10, whiteSpace: "pre-wrap" }}>
                {interactablesJson}
              </pre>
            ) : null}
          </div>
        </>
      ) : null}
    </div>
  );
}
