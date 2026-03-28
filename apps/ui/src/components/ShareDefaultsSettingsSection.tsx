type ShareDefaultsSettingsSectionProps = {
  shareName: string;
  shareDescription: string;
  shareIncludeUrls: boolean;
  shareIncludeScroll: boolean;
  shareIncludeScreenshot: boolean;
  shareIncludeMhtml: boolean;
  shareOutDir: string;
  shareExporting: boolean;
  shareExportError: string;
  shareZipPath: string;
  shareCardText: string;
  shareImporting: boolean;
  shareImportError: string;
  setShareName: (value: string) => void;
  setShareDescription: (value: string) => void;
  requestShareToggle: (
    key: "include_urls" | "include_scroll" | "include_screenshot" | "include_mhtml",
    value: boolean
  ) => void;
  onPickFolder: () => void;
  onExport: () => void;
  onOpenFolder: () => void;
  onCopyShareMessage: () => void;
  onImport: () => void;
};

export function ShareDefaultsSettingsSection({
  shareName,
  shareDescription,
  shareIncludeUrls,
  shareIncludeScroll,
  shareIncludeScreenshot,
  shareIncludeMhtml,
  shareOutDir,
  shareExporting,
  shareExportError,
  shareZipPath,
  shareCardText,
  shareImporting,
  shareImportError,
  setShareName,
  setShareDescription,
  requestShareToggle,
  onPickFolder,
  onExport,
  onOpenFolder,
  onCopyShareMessage,
  onImport,
}: ShareDefaultsSettingsSectionProps) {
  return (
    <div className="card">
      <div className="workspace-header">
        <div>Share Defaults</div>
        <div className="spacer" />
        <button onClick={onExport} disabled={shareExporting}>
          {shareExporting ? "Exporting..." : "Export Template"}
        </button>
      </div>
      <div className="muted" style={{ marginTop: 6 }}>
        Export Workbench canvas state. Sensitive fields default OFF and are remembered.
      </div>
      <div className="share-form">
        <label className="share-field">
          <span className="muted">Template name</span>
          <input
            className="share-input"
            value={shareName}
            onChange={(e) => setShareName(e.target.value)}
            placeholder="Template name"
          />
        </label>
        <label className="share-field">
          <span className="muted">Description (optional)</span>
          <textarea
            className="share-textarea"
            value={shareDescription}
            onChange={(e) => setShareDescription(e.target.value)}
            placeholder="Short description"
            rows={3}
          />
        </label>
      </div>
      <div className="share-options">
        <label className="checkbox">
          <input
            type="checkbox"
            checked={shareIncludeUrls}
            onChange={(e) => requestShareToggle("include_urls", e.target.checked)}
          />
          <span>Include URLs (sanitized)</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={shareIncludeScroll}
            onChange={(e) => requestShareToggle("include_scroll", e.target.checked)}
          />
          <span>Include scroll restore</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={shareIncludeScreenshot}
            onChange={(e) => requestShareToggle("include_screenshot", e.target.checked)}
          />
          <span>Include screenshots</span>
        </label>
        <label className="checkbox">
          <input
            type="checkbox"
            checked={shareIncludeMhtml}
            onChange={(e) => requestShareToggle("include_mhtml", e.target.checked)}
          />
          <span>Include MHTML offline preview</span>
        </label>
      </div>
      <div className="share-actions">
        <button onClick={onPickFolder}>Choose Folder</button>
        {shareOutDir ? (
          <span className="mono share-path">{shareOutDir}</span>
        ) : (
          <span className="muted">Using default output folder.</span>
        )}
      </div>
      {shareExportError ? <div className="muted">{shareExportError}</div> : null}
      {shareZipPath ? (
        <div className="share-result">
          <span className="mono share-path">{shareZipPath}</span>
          <button onClick={onOpenFolder}>Open Folder</button>
          <button onClick={onCopyShareMessage} disabled={!shareCardText}>
            Copy Share Message
          </button>
        </div>
      ) : null}
      <div className="share-divider" />
      <div className="share-import">
        <div className="share-section-title">Import Template</div>
        <button onClick={onImport} disabled={shareImporting}>
          {shareImporting ? "Importing..." : "Import Template..."}
        </button>
        {shareImportError ? <div className="muted">{shareImportError}</div> : null}
      </div>
    </div>
  );
}
