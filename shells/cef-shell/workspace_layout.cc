#include "cef-shell/workspace_layout.h"

#include "cef-shell/win/main_window.h"

namespace aw {

nlohmann::json BuildWorkspaceLayoutState(const MainWindow& window) {
  nlohmann::json layout;
  layout["layout_version"] = "0.1";
  layout["split_ratio"] = window.config().ui_ratio;
  layout["panel_assignments"] = nlohmann::json::object(
      {{kWorkspacePanelId, kWorkspaceWebPanelId}});
  layout["active_panel_id"] = kWorkspacePanelId;
  layout["focus_panel_id"] = kWorkspacePanelId;
  return layout;
}

}  // namespace aw
