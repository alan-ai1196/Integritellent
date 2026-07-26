import type { Ref } from "react";

type WorkbenchPaneHeaderProps = {
  className: string;
  paneColor: string;
  paneDisplayName: string;
  isAddressEditing: boolean;
  isNoteEditing: boolean;
  addressValue: string;
  noteValue: string;
  inputRef: Ref<HTMLInputElement>;
  backTitle: string;
  forwardTitle: string;
  reloadTitle: string;
  canBack: boolean;
  canForward: boolean;
  canReload: boolean;
  showPluginToolbarAction: boolean;
  pluginToolbarTitle: string;
  showQuickResumeToggle: boolean;
  quickResumeEnabled: boolean;
  quickResumeTitle: string;
  showLiveAttach: boolean;
  showPreviewToggle: boolean;
  previewToggleTitle: string;
  isMaximized: boolean;
  onHeaderMouseDown: React.MouseEventHandler<HTMLDivElement>;
  onAddressValueChange: (value: string) => void;
  onNoteValueChange: (value: string) => void;
  onCommitAddressEdit: () => void;
  onCommitNoteEdit: () => void;
  onClearEdit: () => void;
  onTitleClick: React.MouseEventHandler<HTMLSpanElement>;
  onTitleDoubleClick: React.MouseEventHandler<HTMLSpanElement>;
  onBack: () => void;
  onForward: () => void;
  onReload: () => void;
  onPluginToolbarAction: () => void;
  onToggleQuickResume: () => void;
  onAttachLive: () => void;
  onTogglePreview: () => void;
  onMinimize: () => void;
  onToggleMaximize: () => void;
  onClose: () => void;
};

export function WorkbenchPaneHeader({
  className,
  paneColor,
  paneDisplayName,
  isAddressEditing,
  isNoteEditing,
  addressValue,
  noteValue,
  inputRef,
  backTitle,
  forwardTitle,
  reloadTitle,
  canBack,
  canForward,
  canReload,
  showPluginToolbarAction,
  pluginToolbarTitle,
  showQuickResumeToggle,
  quickResumeEnabled,
  quickResumeTitle,
  showLiveAttach,
  showPreviewToggle,
  previewToggleTitle,
  isMaximized,
  onHeaderMouseDown,
  onAddressValueChange,
  onNoteValueChange,
  onCommitAddressEdit,
  onCommitNoteEdit,
  onClearEdit,
  onTitleClick,
  onTitleDoubleClick,
  onBack,
  onForward,
  onReload,
  onPluginToolbarAction,
  onToggleQuickResume,
  onAttachLive,
  onTogglePreview,
  onMinimize,
  onToggleMaximize,
  onClose,
}: WorkbenchPaneHeaderProps) {
  return (
    <div className={className} onMouseDown={onHeaderMouseDown}>
      {isAddressEditing ? (
        <div className="pane-address-line">
          <input
            ref={inputRef}
            className="pane-address-input"
            value={addressValue}
            onChange={(event) => onAddressValueChange(event.target.value)}
            onKeyDown={(event) => {
              if (event.key === "Enter") {
                event.preventDefault();
                onCommitAddressEdit();
              } else if (event.key === "Escape") {
                event.preventDefault();
                onClearEdit();
              }
            }}
            onBlur={onCommitAddressEdit}
            onMouseDown={(event) => event.stopPropagation()}
            spellCheck={false}
            aria-label="Enter address"
            placeholder="https://example.com"
          />
        </div>
      ) : null}
      {!isAddressEditing ? (
        <div className="pane-header-left">
          <span className="pane-color" style={{ background: paneColor }} />
          {isNoteEditing ? (
            <input
              ref={inputRef}
              className="pane-note-input"
              value={noteValue}
              onChange={(event) => onNoteValueChange(event.target.value)}
              onKeyDown={(event) => {
                if (event.key === "Enter") {
                  event.preventDefault();
                  onCommitNoteEdit();
                } else if (event.key === "Escape") {
                  event.preventDefault();
                  onClearEdit();
                }
              }}
              onBlur={onCommitNoteEdit}
              onMouseDown={(event) => event.stopPropagation()}
              spellCheck={false}
              aria-label="Edit pane note"
              placeholder="Add note"
            />
          ) : (
            <span
              className="pane-title"
              onClick={onTitleClick}
              onDoubleClick={onTitleDoubleClick}
              title={paneDisplayName}
            >
              {paneDisplayName}
            </span>
          )}
        </div>
      ) : null}
      {!isAddressEditing ? (
        <div className="pane-header-center">
          <span className="pane-nav-wrap" title={backTitle}>
            <button
              className="pane-nav-button"
              aria-label="Back"
              disabled={!canBack}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                if (!canBack) return;
                onBack();
              }}
            >
              <span className="pane-nav-icon" aria-hidden="true">
                &#8592;
              </span>
            </button>
          </span>
          <span className="pane-nav-wrap" title={forwardTitle}>
            <button
              className="pane-nav-button"
              aria-label="Forward"
              disabled={!canForward}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                if (!canForward) return;
                onForward();
              }}
            >
              <span className="pane-nav-icon" aria-hidden="true">
                &#8594;
              </span>
            </button>
          </span>
          <span className="pane-nav-wrap" title={reloadTitle}>
            <button
              className="pane-nav-button"
              aria-label="Reload"
              disabled={!canReload}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                if (!canReload) return;
                onReload();
              }}
            >
              <span className="pane-nav-icon" aria-hidden="true">
                &#8635;
              </span>
            </button>
          </span>
        </div>
      ) : null}
      {!isAddressEditing ? (
        <div className="pane-header-right">
          {showPluginToolbarAction ? (
            <button
              className="pane-control-button"
              aria-label="Plugin toolbar action"
              title={pluginToolbarTitle}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                onPluginToolbarAction();
              }}
            >
              {/* U+2699 gear: plugin action entry, replacing the cryptic "PLG" label. */}
              <span className="pane-control-icon" aria-hidden="true">
                &#9881;
              </span>
            </button>
          ) : null}
          {showQuickResumeToggle ? (
            <button
              className={`pane-control-button ${quickResumeEnabled ? "active" : ""}`}
              aria-label="Toggle Quick Resume"
              title={quickResumeTitle}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                onToggleQuickResume();
              }}
            >
              <span className="pane-control-icon" aria-hidden="true">
                QR
              </span>
            </button>
          ) : null}
          {showLiveAttach ? (
            <button
              className="pane-control-button"
              aria-label="Live view"
              title="Live view"
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                onAttachLive();
              }}
            >
              <span className="pane-control-icon" aria-hidden="true">
                &#9654;
              </span>
            </button>
          ) : null}
          {showPreviewToggle ? (
            <button
              className="pane-control-button"
              aria-label={previewToggleTitle}
              title={previewToggleTitle}
              onMouseDown={(event) => event.stopPropagation()}
              onClick={(event) => {
                event.stopPropagation();
                onTogglePreview();
              }}
            >
              <span className="pane-control-icon" aria-hidden="true">
                &#9729;
              </span>
            </button>
          ) : null}
          <button
            className="pane-control-button"
            aria-label="Minimize"
            title="Minimize"
            onMouseDown={(event) => event.stopPropagation()}
            onClick={(event) => {
              event.stopPropagation();
              onMinimize();
            }}
          >
            <span className="pane-control-icon" aria-hidden="true">
              &#8211;
            </span>
          </button>
          <button
            className="pane-control-button"
            aria-label={isMaximized ? "Restore" : "Maximize"}
            title={isMaximized ? "Restore" : "Maximize"}
            onMouseDown={(event) => event.stopPropagation()}
            onClick={(event) => {
              event.stopPropagation();
              onToggleMaximize();
            }}
          >
            {isMaximized ? (
              <span className="pane-control-icon" aria-hidden="true">
                &#9632;
              </span>
            ) : (
              <span className="pane-control-icon" aria-hidden="true">
                &#9633;
              </span>
            )}
          </button>
          <button
            className="pane-control-button close"
            aria-label="Close pane"
            title="Close pane"
            onMouseDown={(event) => event.stopPropagation()}
            onClick={(event) => {
              event.stopPropagation();
              onClose();
            }}
          >
            <span className="pane-control-icon" aria-hidden="true">
              &#10005;
            </span>
          </button>
        </div>
      ) : null}
    </div>
  );
}
