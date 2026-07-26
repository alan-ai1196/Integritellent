#pragma once

#include <memory>
#include <string>

#include "cef-shell/win/main_window.h"
#include "app/live_browser_manager.h"
#include "nlohmann/json.hpp"
#include "shell_api/browser_surface.h"
#include "shell_api/devtools_host.h"

namespace aw
{

  // Resolves the live pane targeted by an IPC request: an explicit params
  // "pane_id" wins, then the focused pane, then the first attached pane.
  inline std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params)
  {
    if (!main_window || !main_window->live_manager())
    {
      return "";
    }
    const auto requested = params.value("pane_id", "");
    if (!requested.empty())
    {
      return requested;
    }
    auto focused = main_window->live_manager()->focused_pane_id();
    if (!focused.empty())
    {
      return focused;
    }
    const auto states = main_window->live_manager()->GetStates();
    if (!states.empty())
    {
      return states.front().pane_id;
    }
    return "";
  }

  inline std::shared_ptr<shell_api::IBrowserSurface> GetLiveBrowser(MainWindow *main_window,
                                                                    const std::string &pane_id)
  {
    if (!main_window || !main_window->live_manager())
    {
      return nullptr;
    }
    return main_window->live_manager()->GetBrowserSurface(pane_id);
  }

  inline std::shared_ptr<shell_api::IDevtoolsHost> GetLiveDevTools(MainWindow *main_window,
                                                                   const std::string &pane_id)
  {
    if (!main_window || !main_window->live_manager())
    {
      return nullptr;
    }
    return main_window->live_manager()->GetDevTools(pane_id);
  }

} // namespace aw
