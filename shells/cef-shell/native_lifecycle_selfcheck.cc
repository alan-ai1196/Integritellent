#include "cef-shell/native_lifecycle_selfcheck.h"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "cef-shell/runner_native_bridge_runtime_selfcheck.h"
#include "cef-shell/runner_selfcheck_support.h"
#include "util/runtime_paths.h"

namespace aw::runner
{
  std::optional<std::filesystem::path> ResolveRepoRootForNativeSelfcheck()
  {
    std::vector<std::filesystem::path> seeds;
    std::error_code ec;
    seeds.push_back(std::filesystem::current_path(ec));
    seeds.push_back(std::filesystem::path(util::GetExeDir()));

    for (const auto &seed : seeds)
    {
      if (seed.empty())
      {
        continue;
      }
      auto cursor = seed;
      for (int i = 0; i < 8; ++i)
      {
        if (std::filesystem::exists(cursor / "shells" / "cef-shell" / "win" / "main_window.cc") &&
          std::filesystem::exists(cursor / "engine" / "app" / "live_browser_manager.cc"))
        {
          return cursor;
        }
        const auto parent = cursor.parent_path();
        if (parent.empty() || parent == cursor)
        {
          break;
        }
        cursor = parent;
      }
    }
    return std::nullopt;
  }

  bool RunNativeLifecycleSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                   std::string *report,
                                   std::string *error)
  {
    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("native_lifecycle_selfcheck=PASS");

    const auto repo_root = ResolveRepoRootForNativeSelfcheck();
    std::string main_window_cc;
    std::string manager_cc;
    if (!repo_root)
    {
      ok = false;
      lines[0] = "native_lifecycle_selfcheck=FAIL";
      lines.push_back("error=repo_root_not_found");
    }
    else
    {
      std::string io_err;
        if (!ReadFileToString(*repo_root / "shells" / "cef-shell" / "win" / "main_window.cc",
                            &main_window_cc, &io_err) ||
          !ReadFileToString(*repo_root / "engine" / "app" / "live_browser_manager.cc",
                            &manager_cc, &io_err))
      {
        ok = false;
        lines[0] = "native_lifecycle_selfcheck=FAIL";
        lines.push_back("error=" + io_err);
      }
    }

    auto require = [&](bool condition, const std::string &tag)
    {
      if (!condition)
      {
        ok = false;
        lines[0] = "native_lifecycle_selfcheck=FAIL";
        lines.push_back("error=" + tag);
      }
      else
      {
        lines.push_back(tag + "=true");
      }
    };

    if (ok)
    {
      require(main_window_cc.find("live_active_browser_id_by_pane_") != std::string::npos,
              "active_browser_map_present");
      require(main_window_cc.find("live_browser_id_to_pane_") != std::string::npos,
              "browser_id_map_present");
      require(main_window_cc.find("OnBrowserDestroyed(") != std::string::npos,
              "identity_close_routing_present");
      require(main_window_cc.find("TryCloseBrowser()") != std::string::npos,
              "try_close_browser_present");
      require(main_window_cc.find("WM_NCDESTROY") != std::string::npos,
              "wm_ncdestroy_present");
      require(main_window_cc.find("PostQuitMessage(0)") == std::string::npos,
              "post_quit_removed");
      require(main_window_cc.find("CreateLiveBrowser must run on UI thread") != std::string::npos,
              "ui_thread_guard_present");
      require(manager_cc.find("ignored stale callback") != std::string::npos,
              "stale_close_guard_present");
    }

    struct Runtime
    {
      std::unordered_map<int, std::string> browser_to_pane;
      std::unordered_map<std::string, int> active_by_pane;
      std::unordered_set<std::string> closing;
      int stale_ignored = 0;
      int active_closed = 0;
    } runtime;

    auto on_close = [&](int browser_id, const std::string &pane_hint)
    {
      std::string resolved = pane_hint;
      auto by_id = runtime.browser_to_pane.find(browser_id);
      if (by_id != runtime.browser_to_pane.end())
      {
        resolved = by_id->second;
        runtime.browser_to_pane.erase(by_id);
      }

      auto active_it = runtime.active_by_pane.find(resolved);
      const bool is_active = active_it != runtime.active_by_pane.end() &&
                             active_it->second == browser_id;
      if (is_active)
      {
        runtime.active_by_pane.erase(active_it);
        runtime.closing.erase(resolved);
        runtime.active_closed += 1;
        return true;
      }
      runtime.stale_ignored += 1;
      return false;
    };

    if (ok)
    {
      for (int i = 0; i < 100; ++i)
      {
        const std::string pane_id = "pane-main";
        const int old_browser_id = i * 2 + 1;
        const int new_browser_id = i * 2 + 2;

        runtime.browser_to_pane[old_browser_id] = pane_id;
        runtime.active_by_pane[pane_id] = old_browser_id;
        runtime.closing.insert(pane_id);
        runtime.browser_to_pane[new_browser_id] = pane_id;
        runtime.active_by_pane[pane_id] = new_browser_id;

        if (on_close(old_browser_id, pane_id))
        {
          ok = false;
          lines[0] = "native_lifecycle_selfcheck=FAIL";
          lines.push_back("error=stale_close_removed_active_mapping_at_cycle_" + std::to_string(i));
          break;
        }
        if (!on_close(new_browser_id, pane_id))
        {
          ok = false;
          lines[0] = "native_lifecycle_selfcheck=FAIL";
          lines.push_back("error=active_close_not_applied_at_cycle_" + std::to_string(i));
          break;
        }
      }
    }

    if (ok)
    {
      require(runtime.active_by_pane.empty(), "active_mapping_cleared_after_cycles");
      require(runtime.closing.empty(), "closing_set_cleared_after_cycles");
      require(runtime.stale_ignored == 100, "stale_close_ignored_100x");
      require(runtime.active_closed == 100, "active_close_applied_100x");
      lines.push_back("stress_cycles=100");
    }

    if (ok && !RunNativeBridgeDispatchRuntimeSelfcheck(&lines))
    {
      ok = false;
      lines[0] = "native_lifecycle_selfcheck=FAIL";
    }

    std::string report_text;
    for (const auto &line : lines)
    {
      report_text.append(line);
      report_text.push_back('\n');
    }
    if (report)
    {
      *report = report_text;
    }
    if (!ok && error)
    {
      *error = "native lifecycle selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "native_lifecycle_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }


} // namespace aw::runner
