type SupportSettingsSectionProps = {
  supportIncludeDb: boolean;
  supportIncludeFullActions: boolean;
  supportIncludeSnapshots: boolean;
  supportRedactUrls: boolean;
  supportExporting: boolean;
  supportError: string;
  supportPath: string;
  setSupportIncludeDb: (value: boolean) => void;
  setSupportIncludeFullActions: (value: boolean) => void;
  setSupportIncludeSnapshots: (value: boolean) => void;
  setSupportRedactUrls: (value: boolean) => void;
  onExport: () => void;
  onOpenFolder: () => void;
};

export function SupportSettingsSection({
  supportIncludeDb,
  supportIncludeFullActions,
  supportIncludeSnapshots,
  supportRedactUrls,
  supportExporting,
  supportError,
  supportPath,
  setSupportIncludeDb,
  setSupportIncludeFullActions,
  setSupportIncludeSnapshots,
  setSupportRedactUrls,
  onExport,
  onOpenFolder,
}: SupportSettingsSectionProps) {
  return (
    <div className="card">
      <div className="workspace-header">
        <div>Support Bundle</div>
        <div className="spacer" />
        <button onClick={onExport} disabled={supportExporting}>
          {supportExporting ? "Exporting..." : "Export Support Bundle"}
        </button>
      </div>
      <div className="muted" style={{ marginTop: 6 }}>
        Safe by default. The database is excluded unless you opt in.
      </div>
      <div className="support-options">
        <label className="checkbox">
          <input
            type="checkbox"
            checked={supportIncludeDb}
            onChange={(e) => setSupportIncludeDb(e.target.checked)}
          />
          <span>Include DB (may contain notes)</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={supportIncludeFullActions}
            onChange={(e) => setSupportIncludeFullActions(e.target.checked)}
          />
          <span>Include full actions.jsonl</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={supportIncludeSnapshots}
            onChange={(e) => setSupportIncludeSnapshots(e.target.checked)}
          />
          <span>Include snapshots</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={supportRedactUrls}
            onChange={(e) => setSupportRedactUrls(e.target.checked)}
          />
          <span>Redact URLs</span>
        </label>
      </div>
      {supportError ? <div className="muted">{supportError}</div> : null}
      {supportPath ? (
        <div className="support-result">
          <span className="mono support-path">{supportPath}</span>
          <button onClick={onOpenFolder}>Open Folder</button>
        </div>
      ) : null}
    </div>
  );
}
