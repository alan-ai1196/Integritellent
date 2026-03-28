import type { PluginContextActionMeta } from "../routing/pluginRegistry";

export type WorkbenchPaneIconMenuState = {
  paneId: string;
  state: "minimized" | "closed";
  x: number;
  y: number;
};

type PluginContextItem = {
  pluginId: string;
  item: PluginContextActionMeta;
};

type WorkbenchPaneIconMenuProps = {
  menu: WorkbenchPaneIconMenuState;
  pluginContextItems: PluginContextItem[];
  onOpen: () => void;
  onOpenHere: () => void;
  onPluginAction: (pluginId: string, item: PluginContextActionMeta) => void;
  onDelete: () => void;
  onPermanentDelete: () => void;
  onClose: () => void;
};

export function WorkbenchPaneIconMenu({
  menu,
  pluginContextItems,
  onOpen,
  onOpenHere,
  onPluginAction,
  onDelete,
  onPermanentDelete,
  onClose,
}: WorkbenchPaneIconMenuProps) {
  return (
    <div
      className="pane-icon-menu"
      style={{ left: menu.x, top: menu.y }}
      onMouseDown={(event) => event.stopPropagation()}
      onMouseLeave={onClose}
    >
      <button onClick={onOpen}>Open</button>
      <button onClick={onOpenHere}>Open Here</button>
      {pluginContextItems.map(({ pluginId, item }) => (
        <button
          key={`plugin-context-${pluginId}-${item.action_id}`}
          onClick={() => onPluginAction(pluginId, item)}
        >
          {item.title}
        </button>
      ))}
      <button onClick={onDelete}>Delete</button>
      <button className="danger" onClick={onPermanentDelete}>
        Permanently Delete
      </button>
    </div>
  );
}
