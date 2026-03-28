import {
  buildPreviewEntries,
  columnLabel,
  formatTs,
  formatViewValue,
  propNumber,
  propString,
  shortText,
  type BlockWithProperties,
  type IndexerStatusResponse,
  type LogEventPayloadResponse,
  type OpStatusResponse,
  type QueryViewRow,
  type RunDetailResponse,
  type SchemaRow,
  type ViewCursor,
  type ViewRow,
} from "../lib/workspaceData";

type SystemBlockDetail = {
  loading: boolean;
  error?: string;
  data?: BlockWithProperties;
};

type WorkspaceSectionState = {
  shareImportBanner: string;
  workspaceError: string;
  workspaceSchemas: SchemaRow[];
  workspaceViews: ViewRow[];
  workspaceViewId: string;
  workspaceViewName: string;
  workspaceColumns: string[];
  workspaceRows: QueryViewRow[];
  workspaceNextCursor: ViewCursor | null;
  workspacePropTypes: Record<string, string>;
  workspaceLoading: boolean;
  workspaceSchemaId: string;
  workspaceSchemaName: string;
  reindexFromBeginning: boolean;
  reindexBusy: boolean;
  reindexOp: OpStatusResponse | null;
  reindexTimedOut: boolean;
  reindexLastOpId: string;
  indexerStatus: IndexerStatusResponse | null;
  selectedPageId: string;
  pageTitle: string;
  pageChildren: BlockWithProperties[];
  pageChildrenLoading: boolean;
  pageChildrenError: string;
  systemBlockExpanded: Record<string, boolean>;
  systemBlockDetails: Record<string, SystemBlockDetail>;
  selectedRowId: string;
  runDetail: RunDetailResponse | null;
  runDetailLoading: boolean;
  runDetailError: string;
  selectedEventId: string;
  eventPayload: LogEventPayloadResponse | null;
  eventPayloadLoading: boolean;
  eventPayloadError: string;
};

type WorkspaceSectionActions = {
  dismissShareImportBanner: () => void;
  selectSchema: (schemaId: string) => void;
  selectView: (viewId: string) => void;
  setReindexFromBeginning: (checked: boolean) => void;
  requestReindex: () => void;
  copyReindexDiagnostics: () => void;
  refreshWorkspaceView: () => void;
  loadMoreWorkspaceRows: () => void;
  selectRow: (rowId: string, schemaId: string) => void;
  setPageTitle: (value: string) => void;
  savePageTitle: () => void;
  toggleSystemBlock: (blockId: string, nextExpanded: boolean) => void;
  copyBlockId: (blockId: string) => void;
  moveChildBlock: (blockId: string, newIndex: number) => void;
  deleteChildBlock: (blockId: string) => void;
  updateChildLocal: (blockId: string, key: string, value: string) => void;
  saveChildProp: (blockId: string, key: string, value: string) => void;
  addChildBlock: (type: "paragraph" | "code") => void;
  loadEventPayload: (eventId: string) => void;
  loadMoreEvents: () => void;
};

type WorkspaceSectionProps = {
  state: WorkspaceSectionState;
  actions: WorkspaceSectionActions;
};

export function WorkspaceSection({ state, actions }: WorkspaceSectionProps) {
  const runProps = state.runDetail?.run.properties ?? {};
  const runTitle = state.runDetail
    ? propString(runProps, "_title") || state.runDetail.run.block.id
    : "";
  const runStatus = state.runDetail ? propString(runProps, "_status") : "";
  const runOrigin = state.runDetail ? propString(runProps, "_origin") : "";
  const runUrl = state.runDetail ? propString(runProps, "_url") : "";
  const runStarted = state.runDetail ? propNumber(runProps, "_started_at") : null;
  const runEnded = state.runDetail ? propNumber(runProps, "_ended_at") : null;
  const rowColumns = state.workspaceColumns.length ? state.workspaceColumns : ["_title"];
  const rowGridStyle = {
    gridTemplateColumns: `repeat(${rowColumns.length}, minmax(0, 1fr))`,
  };
  const selectedRow =
    state.selectedRowId && state.workspaceRows.length
      ? state.workspaceRows.find((row) => row.block_id === state.selectedRowId)
      : null;

  return (
    <div className="workspace-shell">
      <div className="card workspace-nav-panel">
        <div className="section-title">Schemas</div>
        {state.workspaceError ? <div className="muted">{state.workspaceError}</div> : null}
        <div className="workspace-nav-list">
          {state.workspaceSchemas.map((schema) => (
            <button
              key={schema.schema_id}
              className={`workspace-nav-item ${
                state.workspaceSchemaId === schema.schema_id ? "active" : ""
              }`}
              onClick={() => actions.selectSchema(schema.schema_id)}
            >
              <div className="workspace-nav-title">{schema.name ?? schema.schema_id}</div>
              <div className="muted">{schema.schema_id}</div>
            </button>
          ))}
          {!state.workspaceSchemas.length && state.workspaceLoading ? (
            <div className="muted">loading...</div>
          ) : null}
        </div>
        <div className="divider" />
        <div className="section-title">Views</div>
        <div className="workspace-nav-list">
          {state.workspaceViews.map((view) => (
            <button
              key={view.view_id}
              className={`workspace-nav-item ${
                state.workspaceViewId === view.view_id ? "active" : ""
              }`}
              onClick={() => actions.selectView(view.view_id)}
            >
              <div className="workspace-nav-title">{view.name ?? view.view_id}</div>
              <div className="muted">{view.view_type}</div>
            </button>
          ))}
          {!state.workspaceViews.length && state.workspaceLoading ? (
            <div className="muted">loading...</div>
          ) : null}
        </div>
      </div>
      <div className="workspace-main">
        {state.shareImportBanner ? (
          <div className="info-banner">
            <span>{state.shareImportBanner}</span>
            <button onClick={actions.dismissShareImportBanner}>Dismiss</button>
          </div>
        ) : null}
        <div className="card workspace-table">
          <div className="workspace-header">
            <div>{state.workspaceSchemaName || "Workspace"}</div>
            <span className="muted">{state.workspaceViewName}</span>
            <div className="spacer" />
            {state.workspaceSchemaId === "runs" ? (
              <>
                <label className="checkbox">
                  <input
                    type="checkbox"
                    checked={state.reindexFromBeginning}
                    onChange={(event) => actions.setReindexFromBeginning(event.target.checked)}
                  />
                  <span>from beginning</span>
                </label>
                <button
                  onClick={actions.requestReindex}
                  disabled={state.workspaceLoading || state.reindexBusy}
                >
                  {state.reindexBusy ? "Reindexing..." : "Reindex logs"}
                </button>
              </>
            ) : null}
            <button onClick={actions.refreshWorkspaceView} disabled={state.workspaceLoading}>
              Refresh
            </button>
            {state.workspaceNextCursor ? (
              <button onClick={actions.loadMoreWorkspaceRows} disabled={state.workspaceLoading}>
                Load more
              </button>
            ) : null}
          </div>
          {state.workspaceLoading ? <div className="muted">loading...</div> : null}
          {state.workspaceError ? <div className="muted">{state.workspaceError}</div> : null}
          {state.workspaceSchemaId === "runs" ? (
            <div className="muted" style={{ marginTop: 6 }}>
              <div>
                Indexer: <span className="mono">{state.indexerStatus?.state || "-"}</span>
                {typeof state.indexerStatus?.last_offset === "number"
                  ? ` · offset ${state.indexerStatus.last_offset}`
                  : ""}
                {state.indexerStatus?.last_error ? ` · ${state.indexerStatus.last_error}` : ""}
              </div>
              {state.reindexOp ? (
                <div>
                  Reindex op: <span className="mono">{state.reindexOp.state}</span>
                  {state.reindexOp.message ? ` · ${state.reindexOp.message}` : ""}
                  <button style={{ marginLeft: 8 }} onClick={actions.copyReindexDiagnostics}>
                    Copy diagnostics
                  </button>
                  {state.reindexTimedOut ? (
                    <button
                      style={{ marginLeft: 8 }}
                      onClick={actions.requestReindex}
                      disabled={state.workspaceLoading || state.reindexBusy}
                    >
                      Retry
                    </button>
                  ) : null}
                </div>
              ) : null}
            </div>
          ) : null}
          <div className="runs-table">
            <div className="runs-row runs-header" style={rowGridStyle}>
              {rowColumns.map((column) => (
                <div key={column} className="cell">
                  {columnLabel(column)}
                </div>
              ))}
            </div>
            {state.workspaceRows.map((row) => (
              <div
                key={row.block_id}
                className={`runs-row ${state.selectedRowId === row.block_id ? "active" : ""}`}
                style={rowGridStyle}
                onClick={() => actions.selectRow(row.block_id, state.workspaceSchemaId)}
              >
                {rowColumns.map((column) => {
                  const rawValue = row.values?.[column];
                  const value =
                    column === "_title" && (rawValue === null || rawValue === undefined)
                      ? row.block_id
                      : rawValue;
                  return (
                    <div key={`${row.block_id}_${column}`} className="cell">
                      {formatViewValue(value, state.workspacePropTypes[column])}
                    </div>
                  );
                })}
              </div>
            ))}
          </div>
          {!state.workspaceRows.length && !state.workspaceLoading ? (
            <div className="muted" style={{ marginTop: 8 }}>
              No rows yet.
            </div>
          ) : null}
        </div>
        <div className="card workspace-detail">
          <div className="workspace-header">
            <div>Detail</div>
            <div className="spacer" />
            {state.selectedRowId ? (
              <span className="mono">{shortText(state.selectedRowId, 18)}</span>
            ) : null}
          </div>
          {!state.selectedRowId ? (
            <div className="muted" style={{ marginTop: 6 }}>
              Select a row to view details.
            </div>
          ) : null}
          {state.selectedRowId && state.workspaceSchemaId === "runs" ? (
            <>
              {state.runDetailLoading ? <div className="muted">loading...</div> : null}
              {state.runDetailError ? <div className="muted">{state.runDetailError}</div> : null}
              {state.runDetail ? (
                <>
                  <div className="detail-section">
                    <div className="section-title">Run</div>
                    <div className="kv-grid">
                      <div className="kv">
                        <span className="muted">Title</span>
                        <span>{runTitle || "-"}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">Status</span>
                        <span>{runStatus || "-"}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">Origin</span>
                        <span>{runOrigin || "-"}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">URL</span>
                        <span>{shortText(runUrl || "-", 40)}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">Started</span>
                        <span>{formatTs(runStarted)}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">Ended</span>
                        <span>{formatTs(runEnded)}</span>
                      </div>
                      <div className="kv">
                        <span className="muted">Updated</span>
                        <span>{formatTs(state.runDetail.run.block.updated_at_ms)}</span>
                      </div>
                    </div>
                  </div>

                  {state.runDetail.rebuilds.length ? (
                    <div className="detail-section">
                      <div className="section-title">Rebuilds</div>
                      <div className="rebuild-list">
                        {state.runDetail.rebuilds.map((rebuild) => {
                          const props = rebuild.properties ?? {};
                          const title = propString(props, "_title") || rebuild.block.id;
                          const status = propString(props, "_status");
                          const reason = propString(props, "_reason");
                          const patch = propString(props, "_patch_summary");
                          return (
                            <div key={rebuild.block.id} className="rebuild-card">
                              <div className="rebuild-title">{shortText(title, 48)}</div>
                              <div className="muted">status: {status || "-"}</div>
                              {reason ? (
                                <div className="muted">reason: {shortText(reason, 60)}</div>
                              ) : null}
                              {patch ? (
                                <div className="muted">patch: {shortText(patch, 60)}</div>
                              ) : null}
                            </div>
                          );
                        })}
                      </div>
                    </div>
                  ) : null}

                  <div className="detail-section">
                    <div className="section-title">Events</div>
                    <div className="events-table">
                      <div className="events-row events-header">
                        <div className="cell">Time</div>
                        <div className="cell">Type</div>
                        <div className="cell">Summary</div>
                      </div>
                      {state.runDetail.events.map((event) => (
                        <div
                          key={event.event_id}
                          className={`events-row ${
                            state.selectedEventId === event.event_id ? "active" : ""
                          }`}
                          onClick={() => actions.loadEventPayload(event.event_id)}
                        >
                          <div className="cell">{formatTs(event.ts_ms)}</div>
                          <div className="cell">{event.event_type}</div>
                          <div className="cell">
                            {shortText(event.summary || event.event_type, 64)}
                          </div>
                        </div>
                      ))}
                    </div>
                    {state.runDetail.events_next_cursor ? (
                      <button
                        style={{ marginTop: 8 }}
                        onClick={actions.loadMoreEvents}
                        disabled={state.runDetailLoading}
                      >
                        Load more events
                      </button>
                    ) : null}
                  </div>

                  <div className="detail-section">
                    <div className="section-title">Payload</div>
                    {state.eventPayloadLoading ? <div className="muted">loading...</div> : null}
                    {state.eventPayloadError ? (
                      <div className="muted">{state.eventPayloadError}</div>
                    ) : null}
                    {state.eventPayload ? (
                      <pre className="mono payload-box">
                        {JSON.stringify(state.eventPayload.payload, null, 2)}
                      </pre>
                    ) : (
                      <div className="muted">Select an event to load payload.</div>
                    )}
                  </div>
                </>
              ) : null}
            </>
          ) : null}
          {state.selectedRowId && state.workspaceSchemaId === "pages" ? (
            <div className="detail-section">
              <div className="section-title">Page editor</div>
              {!state.selectedPageId ? (
                <div className="muted" style={{ marginTop: 6 }}>
                  Select a page to edit.
                </div>
              ) : null}
              {state.selectedPageId ? (
                <>
                  <input
                    className="page-title-input"
                    value={state.pageTitle}
                    onChange={(event) => actions.setPageTitle(event.target.value)}
                    onBlur={actions.savePageTitle}
                    placeholder="Untitled"
                  />
                  {state.pageChildrenError ? (
                    <div className="muted">{state.pageChildrenError}</div>
                  ) : null}
                  {state.pageChildrenLoading ? <div className="muted">loading...</div> : null}
                  <div className="page-blocks">
                    {state.pageChildren.map((child, index) => {
                      const props = child.properties ?? {};
                      const isParagraph = child.block.type === "paragraph";
                      const isCode = child.block.type === "code";
                      const isSystem = !isParagraph && !isCode;
                      const textValue = propString(props, "text");
                      const codeValue = propString(props, "code");
                      const langValue = propString(props, "language");
                      const systemDetail = state.systemBlockDetails[child.block.id];
                      const previewProps = systemDetail?.data?.properties ?? props;
                      const previewEntries = isSystem ? buildPreviewEntries(previewProps) : [];
                      const isExpanded = state.systemBlockExpanded[child.block.id] ?? false;
                      return (
                        <div
                          key={child.block.id}
                          className={`page-block ${isSystem ? "system-block" : ""}`}
                        >
                          {isSystem ? (
                            <>
                              <div className="block-header">
                                <span className="system-block-title">
                                  System block: {child.block.type}
                                </span>
                                <div className="spacer" />
                                <button
                                  onClick={() =>
                                    actions.toggleSystemBlock(child.block.id, !isExpanded)
                                  }
                                >
                                  {isExpanded ? "Hide JSON" : "View JSON"}
                                </button>
                              </div>
                              <div className="system-block-body">
                                <div className="system-block-id">
                                  <span className="muted">block_id</span>
                                  <span className="mono">{child.block.id}</span>
                                  <button
                                    className="system-block-copy"
                                    onClick={() => actions.copyBlockId(child.block.id)}
                                  >
                                    Copy
                                  </button>
                                </div>
                                <div className="system-block-preview">
                                  <div className="muted">Preview</div>
                                  {previewEntries.length ? (
                                    previewEntries.map((entry) => (
                                      <div
                                        key={`${child.block.id}_${entry.key}`}
                                        className="system-block-kv"
                                      >
                                        <span className="muted">{entry.label}</span>
                                        <span>{entry.value}</span>
                                      </div>
                                    ))
                                  ) : (
                                    <div className="muted">(no preview properties)</div>
                                  )}
                                </div>
                                {isExpanded ? (
                                  <div className="system-block-json">
                                    {systemDetail?.loading
                                      ? "loading..."
                                      : systemDetail?.error
                                        ? systemDetail.error
                                        : systemDetail?.data
                                          ? JSON.stringify(
                                              systemDetail.data.properties ?? {},
                                              null,
                                              2
                                            )
                                          : "(no data)"}
                                  </div>
                                ) : null}
                              </div>
                            </>
                          ) : (
                            <>
                              <div className="block-header">
                                <span className="muted">{child.block.type}</span>
                                <div className="spacer" />
                                <button
                                  onClick={() =>
                                    actions.moveChildBlock(child.block.id, index - 1)
                                  }
                                  disabled={index === 0 || state.pageChildrenLoading}
                                >
                                  Up
                                </button>
                                <button
                                  onClick={() =>
                                    actions.moveChildBlock(child.block.id, index + 1)
                                  }
                                  disabled={
                                    index >= state.pageChildren.length - 1 ||
                                    state.pageChildrenLoading
                                  }
                                >
                                  Down
                                </button>
                                <button
                                  onClick={() => actions.deleteChildBlock(child.block.id)}
                                  disabled={state.pageChildrenLoading}
                                >
                                  Delete
                                </button>
                              </div>
                              {isParagraph ? (
                                <textarea
                                  className="page-textarea"
                                  value={textValue}
                                  onChange={(event) =>
                                    actions.updateChildLocal(
                                      child.block.id,
                                      "text",
                                      event.target.value
                                    )
                                  }
                                  onBlur={(event) =>
                                    actions.saveChildProp(
                                      child.block.id,
                                      "text",
                                      event.target.value
                                    )
                                  }
                                  placeholder="Write a paragraph..."
                                />
                              ) : null}
                              {isCode ? (
                                <>
                                  <input
                                    className="page-code-lang"
                                    value={langValue}
                                    onChange={(event) =>
                                      actions.updateChildLocal(
                                        child.block.id,
                                        "language",
                                        event.target.value
                                      )
                                    }
                                    onBlur={(event) =>
                                      actions.saveChildProp(
                                        child.block.id,
                                        "language",
                                        event.target.value
                                      )
                                    }
                                    placeholder="language"
                                  />
                                  <textarea
                                    className="page-code"
                                    value={codeValue}
                                    onChange={(event) =>
                                      actions.updateChildLocal(
                                        child.block.id,
                                        "code",
                                        event.target.value
                                      )
                                    }
                                    onBlur={(event) =>
                                      actions.saveChildProp(
                                        child.block.id,
                                        "code",
                                        event.target.value
                                      )
                                    }
                                    placeholder="Code..."
                                  />
                                </>
                              ) : null}
                            </>
                          )}
                        </div>
                      );
                    })}
                  </div>
                  <div className="page-actions">
                    <button
                      onClick={() => actions.addChildBlock("paragraph")}
                      disabled={state.pageChildrenLoading}
                    >
                      Add paragraph
                    </button>
                    <button
                      onClick={() => actions.addChildBlock("code")}
                      disabled={state.pageChildrenLoading}
                    >
                      Add code
                    </button>
                  </div>
                </>
              ) : null}
            </div>
          ) : null}
          {state.selectedRowId &&
          state.workspaceSchemaId !== "runs" &&
          state.workspaceSchemaId !== "pages" ? (
            <div className="detail-section">
              <div className="section-title">Row detail</div>
              {selectedRow?.values ? (
                <div className="kv-grid">
                  {Object.entries(selectedRow.values).map(([key, value]) => (
                    <div key={key} className="kv">
                      <span className="muted">{columnLabel(key)}</span>
                      <span>{formatViewValue(value, state.workspacePropTypes[key])}</span>
                    </div>
                  ))}
                </div>
              ) : (
                <div className="muted">No detail values available.</div>
              )}
            </div>
          ) : null}
        </div>
      </div>
    </div>
  );
}
