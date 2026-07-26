import type { TemplateEntry } from "../lib/shareTemplatesState";

type TemplatesSectionProps = {
  templatesLoading: boolean;
  templatesError: string;
  templatesBuiltIn: TemplateEntry[];
  templatesUser: TemplateEntry[];
  shareImporting: boolean;
  onOpenExportSettings: () => void;
  onRefresh: () => void;
  onImportTemplate: () => void;
  onImportFromList: (zipPath: string) => void;
  onOpenTemplateFolder: (path: string) => void;
};

type TemplateListCardProps = {
  title: string;
  emptyMessage: string;
  entries: TemplateEntry[];
  onImportFromList: (zipPath: string) => void;
  onOpenTemplateFolder: (path: string) => void;
};

function TemplateListCard({
  title,
  emptyMessage,
  entries,
  onImportFromList,
  onOpenTemplateFolder,
}: TemplateListCardProps) {
  return (
    <div className="card">
      <div className="section-title">{title}</div>
      {entries.length ? (
        <div className="template-list">
          {entries.map((entry) => (
            <div key={entry.id} className="template-card">
              <div className="template-title">{entry.name}</div>
              <div className="muted">
                {entry.description || "No description provided."}
              </div>
              <div className="template-meta">
                Tabs: <span className="mono">{entry.tab_count ?? "-"}</span> · Panes:{" "}
                <span className="mono">{entry.pane_count ?? "-"}</span>
              </div>
              <div className="template-meta">
                Includes: <span className="mono">{templateIncludesLabel(entry)}</span>
              </div>
              <div className="template-actions">
                <button onClick={() => onImportFromList(entry.zip_path)}>
                  Import
                </button>
                {entry.folder_path ? (
                  <button onClick={() => onOpenTemplateFolder(entry.folder_path || entry.zip_path)}>
                    Open folder
                  </button>
                ) : null}
              </div>
            </div>
          ))}
        </div>
      ) : (
        <div className="muted">{emptyMessage}</div>
      )}
    </div>
  );
}

function templateIncludesLabel(entry: TemplateEntry) {
  const inc = entry.included;
  if (!inc) return "-";
  const parts: string[] = [];
  if (inc.urls) parts.push("urls");
  if (inc.scroll) parts.push("scroll");
  if (inc.screenshot) parts.push("screenshot");
  if (inc.mhtml) parts.push("mhtml");
  return parts.length ? parts.join(", ") : "-";
}

export function TemplatesSection({
  templatesLoading,
  templatesError,
  templatesBuiltIn,
  templatesUser,
  shareImporting,
  onOpenExportSettings,
  onRefresh,
  onImportTemplate,
  onImportFromList,
  onOpenTemplateFolder,
}: TemplatesSectionProps) {
  return (
    <div className="templates-shell">
      <div className="card">
        <div className="workspace-header">
          <div>Templates</div>
          <div className="spacer" />
          <button onClick={onOpenExportSettings}>
            Export Template
          </button>
          <button onClick={onImportTemplate} disabled={shareImporting}>
            {shareImporting ? "Importing..." : "Import Template"}
          </button>
          <button onClick={onRefresh} disabled={templatesLoading}>
            Refresh
          </button>
        </div>
        {templatesError ? <div className="error-text">{templatesError}</div> : null}
        {templatesLoading ? <div className="muted">loading...</div> : null}
      </div>
      <div className="templates-grid">
        <TemplateListCard
          title="Built-in templates"
          emptyMessage="No built-in templates found."
          entries={templatesBuiltIn}
          onImportFromList={onImportFromList}
          onOpenTemplateFolder={onOpenTemplateFolder}
        />
        <TemplateListCard
          title="Your templates"
          emptyMessage="No user templates yet."
          entries={templatesUser}
          onImportFromList={onImportFromList}
          onOpenTemplateFolder={onOpenTemplateFolder}
        />
      </div>
    </div>
  );
}
