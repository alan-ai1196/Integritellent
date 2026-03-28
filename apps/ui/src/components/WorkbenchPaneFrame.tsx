import type { ReactNode } from "react";

type WorkbenchPaneFrameProps = {
  paneId: string;
  className: string;
  left: number;
  top: number;
  width: number;
  height: number;
  zIndex: number;
  onFocus: () => void;
  header: ReactNode;
  body: ReactNode;
  onResizeMouseDown: React.MouseEventHandler<HTMLDivElement>;
};

export function WorkbenchPaneFrame({
  paneId,
  className,
  left,
  top,
  width,
  height,
  zIndex,
  onFocus,
  header,
  body,
  onResizeMouseDown,
}: WorkbenchPaneFrameProps) {
  return (
    <div
      className={className}
      style={{
        left,
        top,
        width,
        height,
        zIndex,
      }}
      data-pane-id={paneId}
      onMouseDown={onFocus}
    >
      {header}
      {body}
      <div className="pane-resize" onMouseDown={onResizeMouseDown} />
    </div>
  );
}
