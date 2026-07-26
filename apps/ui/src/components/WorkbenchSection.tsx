import type {
  CSSProperties,
  DragEventHandler,
  MouseEventHandler,
  ReactNode,
  Ref,
  WheelEventHandler,
} from "react";

type WorkbenchEdgeView = {
  id: string;
  weakened: boolean;
  broken: boolean;
  timeTitle: string;
  label?: string | null;
  timeLabel?: string | null;
  from: { x: number; y: number };
  to: { x: number; y: number };
};

type WorkbenchIconView = {
  key: string;
  className: string;
  style: CSSProperties;
  title: string;
  label: string;
  onClick: () => void;
  onContextMenu: React.MouseEventHandler<HTMLButtonElement>;
};

type WorkbenchOfflineCacheView = {
  state: "running" | "success" | "failed" | "canceled" | "timeout";
  reason: string;
  error?: string;
};

type WorkbenchSectionProps = {
  workbenchLoading: boolean;
  workbenchError: string;
  liveError: string;
  offlineCacheState: WorkbenchOfflineCacheView | null;
  onCancelOfflineCache: () => void;
  hasWorkspace: boolean;
  workspaceCreating: boolean;
  workspaceActionError: string;
  draggingTabId: string | null;
  desktopPanActive: boolean;
  canvasRef: Ref<HTMLDivElement>;
  renderableDesktopEdges: WorkbenchEdgeView[];
  iconPaneItems: WorkbenchIconView[];
  showCanvasEmptyState: boolean;
  onCreateWorkspace: () => void;
  onCanvasDragOver: DragEventHandler<HTMLDivElement>;
  onCanvasDrop: DragEventHandler<HTMLDivElement>;
  onCanvasMouseDown: MouseEventHandler<HTMLDivElement>;
  onCanvasWheel: WheelEventHandler<HTMLDivElement>;
  canvasChildren: ReactNode;
};

export function WorkbenchSection({
  workbenchLoading,
  workbenchError,
  liveError,
  offlineCacheState,
  onCancelOfflineCache,
  hasWorkspace,
  workspaceCreating,
  workspaceActionError,
  draggingTabId,
  desktopPanActive,
  canvasRef,
  renderableDesktopEdges,
  iconPaneItems,
  showCanvasEmptyState,
  onCreateWorkspace,
  onCanvasDragOver,
  onCanvasDrop,
  onCanvasMouseDown,
  onCanvasWheel,
  canvasChildren,
}: WorkbenchSectionProps) {
  return (
    <div className="workbench-shell">
      {workbenchLoading ? <div className="workbench-banner">Loading workbench...</div> : null}
      {workbenchError ? <div className="workbench-banner error">{workbenchError}</div> : null}
      {liveError ? <div className="workbench-banner error">{liveError}</div> : null}
      {offlineCacheState?.state === "running" ? (
        <div className="workbench-banner">
          Caching for offline use ({offlineCacheState.reason})…
          <button className="workbench-banner-action" onClick={onCancelOfflineCache}>
            Cancel
          </button>
        </div>
      ) : null}
      {offlineCacheState?.state === "failed" || offlineCacheState?.state === "timeout" ? (
        <div className="workbench-banner error">
          Offline cache {offlineCacheState.state}
          {offlineCacheState.error ? `: ${offlineCacheState.error}` : ""}
        </div>
      ) : null}
      {!hasWorkspace ? (
        <div className="workbench-empty">
          <div className="workbench-empty-title">Create your first workspace</div>
          <div className="muted">Workspaces store tabs, panes, and offline cache state.</div>
          <button onClick={onCreateWorkspace} disabled={workspaceCreating}>
            {workspaceCreating ? "Creating..." : "Create workspace"}
          </button>
          {workspaceActionError ? (
            <div className="error-text" style={{ marginTop: 8 }}>
              {workspaceActionError}
            </div>
          ) : null}
        </div>
      ) : (
        <div
          className={`workbench-canvas ${draggingTabId ? "dragging" : ""} ${
            desktopPanActive ? "panning" : ""
          }`}
          ref={canvasRef}
          onDragOver={onCanvasDragOver}
          onDrop={onCanvasDrop}
          onMouseDown={onCanvasMouseDown}
          onWheel={onCanvasWheel}
        >
          {renderableDesktopEdges.length ? (
            <svg className="desktop-edge-layer" aria-hidden="true">
              {renderableDesktopEdges.map((edge) => (
                <g
                  key={edge.id}
                  className={`desktop-edge ${edge.weakened ? "weakened" : ""} ${
                    edge.broken ? "broken" : ""
                  }`}
                >
                  <title>{edge.timeTitle}</title>
                  <line x1={edge.from.x} y1={edge.from.y} x2={edge.to.x} y2={edge.to.y} />
                  {edge.label ? (
                    <text x={(edge.from.x + edge.to.x) * 0.5} y={(edge.from.y + edge.to.y) * 0.5}>
                      {edge.timeLabel ? `${edge.label} · ${edge.timeLabel}` : edge.label}
                    </text>
                  ) : null}
                </g>
              ))}
            </svg>
          ) : null}
          {iconPaneItems.map((item) => (
            <button
              key={item.key}
              className={item.className}
              style={item.style}
              title={item.title}
              onClick={item.onClick}
              onContextMenu={item.onContextMenu}
            >
              <span className="pane-icon-title">{item.label}</span>
            </button>
          ))}
          {canvasChildren}
          {showCanvasEmptyState ? (
            <div className="workbench-empty canvas-empty">
              <div className="workbench-empty-title">Drag a tab into the canvas</div>
              <div className="muted">Click a tab to restore its pane or drop to create a new one.</div>
            </div>
          ) : null}
        </div>
      )}
    </div>
  );
}
