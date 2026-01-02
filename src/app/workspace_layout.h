#pragma once

#include "nlohmann/json.hpp"

namespace aw {

class MainWindow;

constexpr const char kWorkspacePanelId[] = "panel_web_main";
constexpr const char kWorkspaceWebPanelId[] = "web_panel_main";

nlohmann::json BuildWorkspaceLayoutState(const MainWindow& window);

}  // namespace aw
