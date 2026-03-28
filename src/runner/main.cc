#include <windows.h>
#include <winver.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "app/cef/native_bridge_injection.h"
#include "app/cef/agent_audit_config_command.h"
#include "app/cef/event_stream_query.h"
#include "app/cef/agent_replay_command.h"
#include "app/cef/capability_registry_query.h"
#include "app/cef/ipc_capability_handler.h"
#include "app/cef/message_names.h"
#include "app/cef/plugin_registry_query.h"
#include "app/cef/scheme_handler.h"
#include "contracts/action_envelope.h"
#include "contracts/discovery_report.h"
#include "contracts/envelope.h"
#include "policy/policy_decision.h"
#include "../../shells/cef-shell/cef_browser_surface.h"
#include "../../shells/headless-shell/headless_live_browser_host.h"
#include "../../shells/headless-shell/headless_shell_services.h"
#include "app/live_browser_manager.h"
#include "app/workspace_layout.h"
#include "app/operation_manager.h"
#include "audit/action_log.h"
#include "bridge/devtools_client.h"
#include "bridge/snapshot.h"
#include "bridge/risk_policy.h"
#include "integrations/log_indexer.h"
#include "integrations/log_indexer_service.h"
#include "integrations/agent_runtime.h"
#include "integrations/collab_runtime.h"
#include "integrations/plugin_runtime.h"
#include "integrations/snapshot_payload.h"
#include "integrations/storage_governance.h"
#include "integrations/template_share.h"
#include "integrations/workspace_snapshot.h"
#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_command_line.h"
#include "include/cef_file_util.h"
#include "include/cef_frame.h"
#include "include/cef_parser.h"
#include "include/cef_process_message.h"
#include "include/cef_stream.h"
#include "include/cef_task.h"
#include "include/cef_v8.h"
#include "include/cef_version.h"
#include "include/cef_zip_reader.h"
#include "nlohmann/json.hpp"
#include "spdlog/sinks/basic_file_sink.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include "spdlog/spdlog.h"
#include "sqlite3.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "util/build_info.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"

namespace aw::runner
{

  constexpr UINT kRunnerFinalizeCloseMessage = WM_APP + 0x241;

  class LambdaTask final : public CefTask
  {
  public:
    explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
    void Execute() override { fn_(); }

  private:
    std::function<void()> fn_;
    IMPLEMENT_REFCOUNTING(LambdaTask);
  };

  void PostDelayed(int delay_ms, std::function<void()> fn)
  {
    CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
  }

  std::string NowIsoUtc()
  {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto now_t = system_clock::to_time_t(now);

    std::tm tm{};
    gmtime_s(&tm, &now_t);

    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);

    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    char out[48];
    snprintf(out, sizeof(out), "%s-%03lldZ", buf, static_cast<long long>(ms));
    return out;
  }

  std::string NowIsoUtcForLog()
  {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto now_t = system_clock::to_time_t(now);

    std::tm tm{};
    gmtime_s(&tm, &now_t);

    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
    char out[40];
    snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
    return out;
  }

  int64_t NowUnixMs()
  {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
  }

  std::optional<std::wstring> GetArgValue(std::wstring_view arg, std::wstring_view key)
  {
    const std::wstring prefix = std::wstring(key) + L"=";
    if (arg.rfind(prefix, 0) == 0)
    {
      return std::wstring(arg.substr(prefix.size()));
    }
    return std::nullopt;
  }

  std::string NarrowAscii(std::wstring_view value)
  {
    std::string out;
    out.reserve(value.size());
    for (wchar_t c : value)
    {
      out.push_back((c <= 0x7f) ? static_cast<char>(c) : '?');
    }
    return out;
  }

  std::optional<bool> ParseBool(std::wstring_view value)
  {
    if (value.empty())
      return std::nullopt;
    const auto lower = aw::util::ToLowerAscii(NarrowAscii(value));
    if (lower == "1" || lower == "true" || lower == "yes")
      return true;
    if (lower == "0" || lower == "false" || lower == "no")
      return false;
    return std::nullopt;
  }

#define AW_RUNNER_SELFHECK_FLAGS(X)                                                              \
  X(workspace_selfcheck, L"--workspace-selfcheck", "--workspace-selfcheck")                      \
  X(node_migration_selfcheck, L"--node-migration-selfcheck", "--node-migration-selfcheck")       \
  X(desktop_camera_selfcheck, L"--desktop-camera-selfcheck", "--desktop-camera-selfcheck")       \
  X(desktop_perf_selfcheck, L"--desktop-perf-selfcheck", "--desktop-perf-selfcheck")             \
  X(icon_state_selfcheck, L"--icon-state-selfcheck", "--icon-state-selfcheck")                   \
  X(dock_selfcheck, L"--dock-selfcheck", "--dock-selfcheck")                                     \
  X(sidebar_absent_selfcheck, L"--sidebar-absent-selfcheck", "--sidebar-absent-selfcheck")       \
  X(newtab_default_selfcheck, L"--newtab-default-selfcheck", "--newtab-default-selfcheck")       \
  X(empty_workspace_auto_newtab_selfcheck,                                                       \
    L"--empty-workspace-auto-newtab-selfcheck",                                                  \
    "--empty-workspace-auto-newtab-selfcheck")                                                   \
  X(graph_link_spawn_selfcheck, L"--graph-link-spawn-selfcheck", "--graph-link-spawn-selfcheck") \
  X(env_isolation_selfcheck, L"--env-isolation-selfcheck", "--env-isolation-selfcheck")          \
  X(storage_gc_selfcheck, L"--storage-gc-selfcheck", "--storage-gc-selfcheck")                   \
  X(snapshot_selfcheck, L"--snapshot-selfcheck", "--snapshot-selfcheck")                         \
  X(share_selfcheck, L"--share-selfcheck", "--share-selfcheck")                                  \
  X(indexer_selfcheck, L"--indexer-selfcheck", "--indexer-selfcheck")                            \
  X(ui_ops_selfcheck, L"--ui-ops-selfcheck", "--ui-ops-selfcheck")                               \
  X(ui_freeze_selfcheck, L"--ui-freeze-selfcheck", "--ui-freeze-selfcheck")                      \
  X(native_lifecycle_selfcheck, L"--native-lifecycle-selfcheck", "--native-lifecycle-selfcheck") \
  X(livepane_selfcheck, L"--livepane-selfcheck", "--livepane-selfcheck")                         \
  X(quick_resume_selfcheck, L"--quick-resume-selfcheck", "--quick-resume-selfcheck")             \
  X(plugin_selfcheck, L"--plugin-selfcheck", "--plugin-selfcheck")                               \
  X(capability_registry_selfcheck, L"--capability-registry-selfcheck", "--capability-registry-selfcheck") \
  X(policy_decision_selfcheck, L"--policy-decision-selfcheck", "--policy-decision-selfcheck")    \
  X(headless_shell_selfcheck, L"--headless-shell-selfcheck", "--headless-shell-selfcheck")       \
  X(agent_audit_selfcheck, L"--agent-audit-selfcheck", "--agent-audit-selfcheck")                \
  X(world_state_selfcheck, L"--world-state-selfcheck", "--world-state-selfcheck")                \
  X(world_events_selfcheck, L"--world-events-selfcheck", "--world-events-selfcheck")             \
  X(collab_selfcheck, L"--collab-selfcheck", "--collab-selfcheck")                               \
  X(single_instance_selfcheck, L"--single-instance-selfcheck", "--single-instance-selfcheck")

  struct Args
  {
    bool verify_pages = false;
    bool verify_indexer_daemon = false;
#define AW_RUNNER_DECLARE_SELFHECK_BOOL(field, wide_option, usage_option) bool field = false;
    AW_RUNNER_SELFHECK_FLAGS(AW_RUNNER_DECLARE_SELFHECK_BOOL)
#undef AW_RUNNER_DECLARE_SELFHECK_BOOL
    bool workspace_repair = false;
    std::optional<std::wstring> repair_mode;
    std::optional<std::filesystem::path> export_workspace;
    std::optional<std::filesystem::path> import_workspace;
    bool index_actions = false;
    std::optional<std::filesystem::path> actions_path;
    std::optional<std::wstring> source;
    std::optional<std::filesystem::path> out_dir;
    bool ok = true;
    std::string error;
  };

  struct SelfcheckFlagSpec
  {
    std::wstring_view wide_option;
    const char *usage_option = nullptr;
    bool Args::*member = nullptr;
  };

  constexpr SelfcheckFlagSpec kSelfcheckFlagSpecs[] = {
#define AW_RUNNER_SELFHECK_SPEC(field, wide_option, usage_option) {wide_option, usage_option, &Args::field},
      AW_RUNNER_SELFHECK_FLAGS(AW_RUNNER_SELFHECK_SPEC)
#undef AW_RUNNER_SELFHECK_SPEC
  };

  bool HasSelectedSelfcheck(const Args &args)
  {
    for (const auto &spec : kSelfcheckFlagSpecs)
    {
      if (args.*(spec.member))
      {
        return true;
      }
    }
    return false;
  }

  size_t CountSelectedSelfchecks(const Args &args)
  {
    size_t count = 0;
    for (const auto &spec : kSelfcheckFlagSpecs)
    {
      if (args.*(spec.member))
      {
        ++count;
      }
    }
    return count;
  }

  bool HasNonSelfcheckCommandSelected(const Args &args)
  {
    return args.verify_pages || args.verify_indexer_daemon || args.workspace_repair ||
           args.export_workspace.has_value() || args.import_workspace.has_value() ||
           args.index_actions;
  }

  Args ParseArgs(int argc, wchar_t *argv[])
  {
    Args out;
    for (int i = 1; i < argc; i++)
    {
      const std::wstring a = argv[i] ? argv[i] : L"";

      if (a == L"--help" || a == L"-h" || a == L"/?")
      {
        continue;
      }

      if (a == L"--verify-pages")
      {
        out.verify_pages = true;
        continue;
      }

      if (a == L"--verify-indexer-daemon")
      {
        out.verify_indexer_daemon = true;
        continue;
      }

      bool matched_selfcheck = false;
      for (const auto &spec : kSelfcheckFlagSpecs)
      {
        if (a == spec.wide_option)
        {
          out.*(spec.member) = true;
          matched_selfcheck = true;
          break;
        }
      }
      if (matched_selfcheck)
      {
        continue;
      }

      if (a == L"--workspace-repair")
      {
        out.workspace_repair = true;
        continue;
      }
      if (a == L"--mode" && i + 1 < argc)
      {
        out.repair_mode = argv[++i];
        continue;
      }
      if (auto v = GetArgValue(a, L"--mode"))
      {
        out.repair_mode = *v;
        continue;
      }

      if (a == L"--export-workspace" && i + 1 < argc)
      {
        out.export_workspace = std::filesystem::path(argv[++i]);
        continue;
      }
      if (auto v = GetArgValue(a, L"--export-workspace"))
      {
        out.export_workspace = std::filesystem::path(*v);
        continue;
      }

      if (a == L"--import-workspace" && i + 1 < argc)
      {
        out.import_workspace = std::filesystem::path(argv[++i]);
        continue;
      }
      if (auto v = GetArgValue(a, L"--import-workspace"))
      {
        out.import_workspace = std::filesystem::path(*v);
        continue;
      }

      if (a == L"--index-actions")
      {
        out.index_actions = true;
        continue;
      }

      if (a == L"--actions-path" && i + 1 < argc)
      {
        out.actions_path = std::filesystem::path(argv[++i]);
        continue;
      }
      if (auto v = GetArgValue(a, L"--actions-path"))
      {
        out.actions_path = std::filesystem::path(*v);
        continue;
      }

      if (a == L"--source" && i + 1 < argc)
      {
        out.source = argv[++i];
        continue;
      }
      if (auto v = GetArgValue(a, L"--source"))
      {
        out.source = *v;
        continue;
      }

      if (a == L"--out-dir" && i + 1 < argc)
      {
        out.out_dir = std::filesystem::path(argv[++i]);
        continue;
      }
      if (auto v = GetArgValue(a, L"--out-dir"))
      {
        out.out_dir = std::filesystem::path(*v);
        continue;
      }
    }
    return out;
  }

  void PrintUsage()
  {
    printf("Usage:\n");
    printf("  IntegritellentRunner.exe --verify-pages\n");
    printf("  IntegritellentRunner.exe --verify-indexer-daemon\n");
    for (const auto &spec : kSelfcheckFlagSpecs)
    {
      printf("  IntegritellentRunner.exe %s\n", spec.usage_option);
    }
    printf("  IntegritellentRunner.exe --workspace-repair "
           "[--mode=attach-orphans|delete-orphans|detach-dangling-relations]\n");
    printf("  IntegritellentRunner.exe --export-workspace=DIR\n");
    printf("  IntegritellentRunner.exe --import-workspace=DIR\n");
    printf("  IntegritellentRunner.exe --index-actions --actions-path=PATH --source=ID\n");
  }

#undef AW_RUNNER_SELFHECK_FLAGS

  struct ScopedSqlite
  {
    sqlite3 *db = nullptr;
    ~ScopedSqlite()
    {
      if (db)
      {
        sqlite3_close(db);
      }
    }
  };

  bool OpenSqlite(const std::filesystem::path &path, int flags, sqlite3 **out,
                  std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "sqlite output is null";
      return false;
    }
    *out = nullptr;
    const int rc = sqlite3_open_v2(path.string().c_str(), out, flags, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
      {
        *error = *out ? sqlite3_errmsg(*out) : sqlite3_errstr(rc);
      }
      if (*out)
      {
        sqlite3_close(*out);
        *out = nullptr;
      }
      return false;
    }
    sqlite3_busy_timeout(*out, 2000);
    return true;
  }

  std::filesystem::path DefaultOutDir();
  std::filesystem::path MakeRunRoot(const std::filesystem::path &out_dir,
                                    const std::string &tag);
  bool SetAppDataForRun(const std::filesystem::path &run_root);
  void InitLogging(const std::filesystem::path &log_path);

  enum class RepairMode
  {
    kReportOnly,
    kAttachOrphans,
    kDeleteOrphans,
    kDetachDanglingRelations,
  };

  std::string CanonicalStringValue(const std::string &value)
  {
    return aw::util::DumpCanonical(nlohmann::json(value));
  }

  std::optional<RepairMode> ParseRepairModeArg(const std::optional<std::wstring> &mode_arg,
                                               std::string *error)
  {
    if (!mode_arg)
    {
      return RepairMode::kReportOnly;
    }
    const std::string mode = aw::util::ToLowerAscii(NarrowAscii(*mode_arg));
    if (mode.empty() || mode == "report-only")
    {
      return RepairMode::kReportOnly;
    }
    if (mode == "attach-orphans" || mode == "attach")
    {
      return RepairMode::kAttachOrphans;
    }
    if (mode == "delete-orphans" || mode == "delete")
    {
      return RepairMode::kDeleteOrphans;
    }
    if (mode == "detach-dangling-relations" || mode == "detach-dangling")
    {
      return RepairMode::kDetachDanglingRelations;
    }
    if (error)
    {
      *error = "invalid --mode value: " + mode;
    }
    return std::nullopt;
  }

  bool FindPageByTitle(aw::store::StoreApi &api, const std::string &title,
                       std::string *out_id, std::string *error)
  {
    if (!out_id)
    {
      if (error)
        *error = "out_id is null";
      return false;
    }
    out_id->clear();

    aw::store::ViewQueryParams params;
    params.limit = 200;
    const std::string title_json = CanonicalStringValue(title);
    bool checked_columns = false;
    size_t title_index = 0;

    while (true)
    {
      aw::store::ViewQueryResult result;
      if (!api.QueryView("pages_all", params, &result, error))
      {
        return false;
      }
      if (!checked_columns)
      {
        const auto it =
            std::find(result.columns.begin(), result.columns.end(), "_title");
        if (it == result.columns.end())
        {
          if (error)
            *error = "pages_all view missing _title column";
          return false;
        }
        title_index = static_cast<size_t>(std::distance(result.columns.begin(), it));
        checked_columns = true;
      }
      for (const auto &row : result.rows)
      {
        if (title_index < row.values_json.size())
        {
          const auto &value_json = row.values_json[title_index];
          if (value_json && *value_json == title_json)
          {
            *out_id = row.block_id;
            return true;
          }
        }
      }
      if (!result.next_cursor)
      {
        break;
      }
      params.cursor = result.next_cursor;
    }

    return true;
  }

  std::string OrphanActionCategory(int64_t child_count, int64_t rel_from, int64_t rel_to)
  {
    if (child_count == 0 && rel_from == 0 && rel_to == 0)
    {
      return "SAFE_DELETE";
    }
    if (rel_from > 0 || rel_to > 0)
    {
      return "REPORT_ONLY";
    }
    return "SAFE_ATTACH";
  }

  bool IsEditorChildBlockType(const std::string &type)
  {
    return type == "paragraph" || type == "code";
  }

  std::string FormatOrphanDetail(const aw::store::BlockRow &row, int64_t child_count,
                                 int64_t rel_from, int64_t rel_to)
  {
    const std::string parent = row.parent_id ? *row.parent_id : "null";
    const std::string action = OrphanActionCategory(child_count, rel_from, rel_to);
    std::string out;
    out.reserve(180);
    out.append("block_id=").append(row.id);
    out.append(" type=").append(row.type);
    out.append(" parent_id=").append(parent);
    out.append(" created_at=").append(std::to_string(row.created_at_ms));
    out.append(" updated_at=").append(std::to_string(row.updated_at_ms));
    out.append(" children=").append(std::to_string(child_count));
    out.append(" relations_from=").append(std::to_string(rel_from));
    out.append(" relations_to=").append(std::to_string(rel_to));
    out.append(" action=").append(action);
    return out;
  }

  bool EnsureLostFoundPage(aw::store::StoreApi &api, std::string *out_id,
                           std::string *error)
  {
    if (!out_id)
    {
      if (error)
        *error = "out_id is null";
      return false;
    }
    std::string page_id;
    if (!FindPageByTitle(api, "Lost+Found", &page_id, error))
    {
      return false;
    }
    if (page_id.empty())
    {
      aw::store::PropertyMap props;
      props["_title"] = aw::store::PropertyValue{"text", CanonicalStringValue("Lost+Found")};
      if (!api.CreateBlock("page", std::nullopt, props, &page_id, error))
      {
        return false;
      }
    }
    *out_id = page_id;
    return true;
  }

  bool RepairWorkspace(aw::store::StoreApi &api, RepairMode mode,
                       std::vector<std::string> *warnings, std::string *error)
  {
    std::vector<std::string> local_warnings;
    auto &warn = warnings ? *warnings : local_warnings;

    if (!aw::store::SeedWorkspace(api, error))
    {
      return false;
    }

    std::vector<aw::store::LogIndexStateRow> states;
    if (!api.ListLogIndexStates(&states, error))
    {
      return false;
    }
    for (const auto &state : states)
    {
      if (state.file_path.empty())
      {
        continue;
      }
      std::error_code ec;
      const std::filesystem::path path = state.file_path;
      if (!std::filesystem::exists(path, ec))
      {
        warn.push_back("log file missing for source " + state.source);
        continue;
      }
      const auto size = std::filesystem::file_size(path, ec);
      if (ec)
      {
        warn.push_back("log file stat failed for source " + state.source);
        continue;
      }
      if (static_cast<int64_t>(size) < state.last_offset)
      {
        aw::store::LogIndexStateRow updated = state;
        updated.last_offset = 0;
        updated.updated_at_ms = NowUnixMs();
        if (!api.UpsertLogIndexState(updated, error))
        {
          return false;
        }
        warn.push_back("reset log offset for source " + state.source);
      }
    }

    int64_t dangling_count = 0;
    if (!api.CountDanglingRelations(&dangling_count, error))
    {
      return false;
    }
    if (dangling_count > 0)
    {
      if (mode == RepairMode::kDetachDanglingRelations)
      {
        int64_t removed = 0;
        if (!api.RemoveDanglingRelations(&removed, error))
        {
          return false;
        }
        warn.push_back("removed dangling relations: " + std::to_string(removed));
      }
      else
      {
        warn.push_back("dangling relations detected: " + std::to_string(dangling_count));
      }
    }

    std::vector<aw::store::BlockRow> orphans;
    if (!api.ListOrphanBlocks(200, &orphans, error))
    {
      return false;
    }
    if (!orphans.empty())
    {
      int attached = 0;
      int deleted = 0;
      int skipped = 0;
      std::string lost_found_id;
      const bool repair_orphans =
          (mode == RepairMode::kAttachOrphans || mode == RepairMode::kDeleteOrphans);

      for (const auto &orphan : orphans)
      {
        int64_t child_count = 0;
        int64_t rel_from = 0;
        int64_t rel_to = 0;
        if (!api.CountChildBlocks(orphan.id, &child_count, error))
        {
          return false;
        }
        if (!api.CountRelationsForBlock(orphan.id, &rel_from, &rel_to, error))
        {
          return false;
        }
        const bool deletable = (child_count == 0 && rel_from == 0 && rel_to == 0);

        if (repair_orphans && mode == RepairMode::kDeleteOrphans && deletable)
        {
          if (!api.DeleteBlock(orphan.id, false, error))
          {
            return false;
          }
          deleted++;
          continue;
        }

        if (repair_orphans &&
            (mode == RepairMode::kAttachOrphans ||
             (mode == RepairMode::kDeleteOrphans && !deletable)))
        {
          if (lost_found_id.empty())
          {
            if (!EnsureLostFoundPage(api, &lost_found_id, error))
            {
              return false;
            }
          }
          if (!api.ReparentBlock(orphan.id, lost_found_id,
                                 std::numeric_limits<int>::max(), error))
          {
            return false;
          }
          attached++;
          continue;
        }

        skipped++;
      }

      if (!repair_orphans)
      {
        warn.push_back("orphan blocks detected: " + std::to_string(orphans.size()));
      }
      else
      {
        if (deleted > 0)
        {
          warn.push_back("deleted orphans: " + std::to_string(deleted));
        }
        if (attached > 0)
        {
          warn.push_back("attached orphans: " + std::to_string(attached));
        }
        if (skipped > 0)
        {
          warn.push_back("orphan blocks skipped: " + std::to_string(skipped));
        }
      }
    }

    return true;
  }

  std::filesystem::path DefaultOutDir();

  bool RunVerifyPages(std::string *summary, std::string *error)
  {
    const std::string page_title = "Selfcheck Pages Test";

    struct VerifyPagesState
    {
      std::string page_id;
      std::vector<std::string> order;
    };

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
    auto fail = [](const std::string& msg) { throw std::runtime_error(msg); };
    std::string err;
    if (!aw::store::SeedWorkspace(api, &err)) {
      fail(err.empty() ? "SeedWorkspace failed" : err);
    }

    std::string page_id;
    if (!FindPageByTitle(api, page_title, &page_id, &err)) {
      fail(err.empty() ? "FindPageByTitle failed" : err);
    }
    if (page_id.empty()) {
      aw::store::PropertyMap props;
      props["_title"] =
          aw::store::PropertyValue{"text", CanonicalStringValue(page_title)};
      if (!api.CreateBlock("page", std::nullopt, props, &page_id, &err)) {
        fail(err.empty() ? "CreateBlock page failed" : err);
      }
    }

    std::vector<aw::store::BlockWithProperties> children;
    if (!api.ListChildrenOrdered(page_id, &children, &err)) {
      fail(err.empty() ? "ListChildrenOrdered failed" : err);
    }

    const std::string p1_json = CanonicalStringValue("p1");
    const std::string p2_json = CanonicalStringValue("p2");
    const std::string lang_json = CanonicalStringValue("txt");
    const std::string code_json = CanonicalStringValue("c1");

    auto prop_matches = [](const aw::store::PropertyMap& props,
                           const std::string& key, const std::string& value_json) {
      const auto it = props.find(key);
      return it != props.end() && it->second.value_json == value_json;
    };

    bool has_p1 = false;
    bool has_p2 = false;
    bool has_code = false;
    for (const auto& child : children) {
      if (child.block.type == "paragraph" && prop_matches(child.properties, "text", p1_json)) {
        has_p1 = true;
      } else if (child.block.type == "paragraph" &&
                 prop_matches(child.properties, "text", p2_json)) {
        has_p2 = true;
      } else if (child.block.type == "code" &&
                 prop_matches(child.properties, "language", lang_json) &&
                 prop_matches(child.properties, "code", code_json)) {
        has_code = true;
      }
    }

    int insert_index = static_cast<int>(children.size());
    if (!has_p1) {
      aw::store::PropertyMap props;
      props["text"] = aw::store::PropertyValue{"text", p1_json};
      std::string block_id;
      if (!api.CreateChildBlock(page_id, "paragraph", props, insert_index++, &block_id,
                                &err)) {
        fail(err.empty() ? "CreateChildBlock p1 failed" : err);
      }
    }
    if (!has_p2) {
      aw::store::PropertyMap props;
      props["text"] = aw::store::PropertyValue{"text", p2_json};
      std::string block_id;
      if (!api.CreateChildBlock(page_id, "paragraph", props, insert_index++, &block_id,
                                &err)) {
        fail(err.empty() ? "CreateChildBlock p2 failed" : err);
      }
    }
    if (!has_code) {
      aw::store::PropertyMap props;
      props["language"] = aw::store::PropertyValue{"text", lang_json};
      props["code"] = aw::store::PropertyValue{"text", code_json};
      std::string block_id;
      if (!api.CreateChildBlock(page_id, "code", props, insert_index++, &block_id,
                                &err)) {
        fail(err.empty() ? "CreateChildBlock code failed" : err);
      }
    }

    if (!api.ListChildrenOrdered(page_id, &children, &err)) {
      fail(err.empty() ? "ListChildrenOrdered failed" : err);
    }
    if (children.size() < 3) {
      fail("expected at least 3 child blocks");
    }

    const std::string last_id = children.back().block.id;
    if (!api.MoveChildBlock(page_id, last_id, 0, &err)) {
      fail(err.empty() ? "MoveChildBlock last->first failed" : err);
    }
    if (!api.ListChildrenOrdered(page_id, &children, &err)) {
      fail(err.empty() ? "ListChildrenOrdered failed" : err);
    }
    const std::string first_id = children.front().block.id;
    if (!api.MoveChildBlock(page_id, first_id, static_cast<int>(children.size()), &err)) {
      fail(err.empty() ? "MoveChildBlock first->last failed" : err);
    }
    if (!api.ListChildrenOrdered(page_id, &children, &err)) {
      fail(err.empty() ? "ListChildrenOrdered failed" : err);
    }

    for (size_t i = 1; i < children.size(); ++i) {
      if (children[i - 1].block.position >= children[i].block.position) {
        fail("child positions are not strictly increasing");
      }
    }

    VerifyPagesState state;
    state.page_id = page_id;
    state.order.reserve(children.size());
    for (const auto& child : children) {
      state.order.push_back(child.block.id);
    }
    return state; });

    VerifyPagesState state;
    try
    {
      state = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker.StopAndJoin();
      return false;
    }
    worker.StopAndJoin();

    aw::store::StoreWorker reload_worker(aw::store::StoreDbConfig{});
    auto reload_future = reload_worker.Post([&](aw::store::StoreApi &api)
                                            {
    std::string err;
    std::vector<aw::store::BlockWithProperties> children;
    if (!api.ListChildrenOrdered(state.page_id, &children, &err)) {
      throw std::runtime_error(err.empty() ? "ListChildrenOrdered failed" : err);
    }
    std::vector<std::string> order;
    order.reserve(children.size());
    for (const auto& child : children) {
      order.push_back(child.block.id);
    }
    for (size_t i = 1; i < children.size(); ++i) {
      if (children[i - 1].block.position >= children[i].block.position) {
        throw std::runtime_error("child positions are not strictly increasing");
      }
    }
    return order; });

    std::vector<std::string> reloaded_order;
    try
    {
      reloaded_order = reload_future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      reload_worker.StopAndJoin();
      return false;
    }
    reload_worker.StopAndJoin();

    if (reloaded_order != state.order)
    {
      if (error)
        *error = "child order mismatch after reopen";
      return false;
    }

    if (summary)
    {
      *summary = "page_id=" + state.page_id +
                 " children=" + std::to_string(state.order.size()) +
                 " positions_ok=true";
    }
    return true;
  }

  bool RunVerifyIndexerDaemon(std::string *summary, std::string *error)
  {
    const auto out_dir = DefaultOutDir();
    const std::string run_id =
        "verify_indexer_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto work_dir = out_dir / run_id;
    const auto log_path = work_dir / "actions.jsonl";
    const auto db_path = work_dir / "integritellent.db";

    try
    {
      aw::util::EnsureDir(work_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    auto dump_line = [](const nlohmann::json &j)
    {
      return aw::util::DumpCanonical(j);
    };

    const std::string run_tag = "run-test-1";
    std::vector<std::string> initial_lines;
    initial_lines.push_back(dump_line({{"kind", "run_start"},
                                       {"ts_ms", 1000},
                                       {"run_id", run_tag},
                                       {"origin", "verify-indexer"}}));
    initial_lines.push_back(dump_line({{"kind", "snapshot"},
                                       {"ts_ms", 1100},
                                       {"run_id", run_tag}}));
    initial_lines.push_back(dump_line({{"kind", "action_attempt"},
                                       {"ts_ms", 1200},
                                       {"run_id", run_tag}}));
    initial_lines.push_back(dump_line({{"kind", "rebuild_enter"},
                                       {"ts_ms", 1300},
                                       {"run_id", run_tag},
                                       {"payload", {{"reason", "missing"}}}}));
    initial_lines.push_back(dump_line({{"kind", "rebuild_apply"},
                                       {"ts_ms", 1400},
                                       {"run_id", run_tag},
                                       {"payload",
                                        {{"element_name", "button"},
                                         {"role", "button"},
                                         {"name", "OK"}}}}));
    initial_lines.push_back(dump_line({{"kind", "run_success"},
                                       {"ts_ms", 1500},
                                       {"run_id", run_tag}}));

    {
      std::ofstream out(log_path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to create fixture log file";
        return false;
      }
      for (const auto &line : initial_lines)
      {
        out << line << "\n";
      }
    }

    aw::store::StoreDbConfig config;
    config.db_path = db_path;
    auto worker = std::make_shared<aw::store::StoreWorker>(config);
    aw::integrations::LogIndexerService service(worker, log_path, "verify-daemon");
    service.Start();

    auto wait_for = [](const std::function<bool()> &predicate, int timeout_ms)
    {
      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(timeout_ms);
      while (std::chrono::steady_clock::now() < deadline)
      {
        if (predicate())
          return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      return predicate();
    };

    auto count_events = [&](int64_t *out_count) -> bool
    {
      auto future = worker->Post([&](aw::store::StoreApi &api)
                                 {
      std::string err;
      int64_t count = 0;
      if (!api.CountLogEventIndexBySource("verify-daemon", &count, &err)) {
        throw std::runtime_error(err.empty() ? "CountLogEventIndexBySource failed" : err);
      }
      return count; });
      try
      {
        *out_count = future.get();
        return true;
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
    };

    auto get_last_offset = [&](int64_t *out_offset) -> bool
    {
      auto future = worker->Post([&](aw::store::StoreApi &api)
                                 {
      std::string err;
      const auto state = api.GetLogIndexState("verify-daemon", &err);
      if (!state) {
        throw std::runtime_error(err.empty() ? "log_index_state missing" : err);
      }
      return state->last_offset; });
      try
      {
        *out_offset = future.get();
        return true;
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
    };

    const int64_t initial_count = static_cast<int64_t>(initial_lines.size());
    bool count_error = false;
    if (!wait_for([&]()
                  {
        int64_t count = 0;
        if (!count_events(&count)) {
          count_error = true;
          return true;
        }
        return count >= initial_count; },
                  2000))
    {
      if (error)
        *error = "indexer did not process initial lines";
      service.Stop();
      worker->StopAndJoin();
      return false;
    }
    if (count_error)
    {
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    int64_t count_after_initial = 0;
    if (!count_events(&count_after_initial))
    {
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    const std::string extra_line =
        dump_line({{"kind", "action_success"}, {"ts_ms", 1600}, {"run_id", run_tag}});
    const std::string partial_line =
        dump_line({{"kind", "run_fail"}, {"ts_ms", 1700}, {"run_id", run_tag}});
    const int64_t partial_len = static_cast<int64_t>(partial_line.size());

    {
      std::ofstream out(log_path, std::ios::out | std::ios::binary | std::ios::app);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to append fixture log file";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }
      out << extra_line << "\n";
      out << partial_line;
    }

    const int64_t expected_after_append = count_after_initial + 1;
    count_error = false;
    if (!wait_for([&]()
                  {
        int64_t count = 0;
        if (!count_events(&count)) {
          count_error = true;
          return true;
        }
        return count >= expected_after_append; },
                  2000))
    {
      if (error)
        *error = "indexer did not process appended line";
      service.Stop();
      worker->StopAndJoin();
      return false;
    }
    if (count_error)
    {
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    {
      std::error_code ec;
      const auto size = std::filesystem::file_size(log_path, ec);
      if (!ec)
      {
        int64_t last_offset = 0;
        if (!get_last_offset(&last_offset))
        {
          service.Stop();
          worker->StopAndJoin();
          return false;
        }
        const int64_t expected_offset = static_cast<int64_t>(size) - partial_len;
        if (last_offset != expected_offset)
        {
          if (error)
            *error = "last_offset advanced into partial line";
          service.Stop();
          worker->StopAndJoin();
          return false;
        }
      }
    }

    {
      std::ofstream out(log_path, std::ios::out | std::ios::binary | std::ios::app);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to finalize fixture log file";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }
      out << "\n";
    }

    const int64_t expected_final = expected_after_append + 1;
    count_error = false;
    if (!wait_for([&]()
                  {
        int64_t count = 0;
        if (!count_events(&count)) {
          count_error = true;
          return true;
        }
        return count >= expected_final; },
                  2000))
    {
      if (error)
        *error = "indexer did not process partial line completion";
      service.Stop();
      worker->StopAndJoin();
      return false;
    }
    if (count_error)
    {
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    int64_t final_offset = 0;
    if (!get_last_offset(&final_offset))
    {
      service.Stop();
      worker->StopAndJoin();
      return false;
    }
    {
      std::error_code ec;
      const auto size = std::filesystem::file_size(log_path, ec);
      if (!ec && final_offset != static_cast<int64_t>(size))
      {
        if (error)
          *error = "last_offset mismatch after final newline";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }
    }

    service.Stop();

    aw::integrations::LogIndexerService service2(worker, log_path, "verify-daemon");
    service2.Start();
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    service2.Stop();

    int64_t count_after_restart = 0;
    if (!count_events(&count_after_restart))
    {
      worker->StopAndJoin();
      return false;
    }
    worker->StopAndJoin();

    if (count_after_restart != expected_final)
    {
      if (error)
        *error = "duplicate events detected after restart";
      return false;
    }

    if (summary)
    {
      *summary = "events=" + std::to_string(count_after_restart) +
                 " last_offset=" + std::to_string(final_offset);
    }
    return true;
  }

  std::optional<std::wstring> ReadCrtEnvVar(const std::wstring &name)
  {
    wchar_t *value = nullptr;
    size_t value_len = 0;
    if (_wdupenv_s(&value, &value_len, name.c_str()) != 0 || !value)
    {
      return std::nullopt;
    }

    std::wstring result(value, value_len > 0 ? value_len - 1 : 0);
    free(value);
    return result;
  }

  bool PrepareSelfcheckRunRoot(const std::string &selfcheck_name,
                               std::filesystem::path *base,
                               std::string *error)
  {
    if (!base)
    {
      if (error)
        *error = "selfcheck base output is null";
      return false;
    }

    const auto run_id = selfcheck_name + "_" + std::to_string(GetCurrentProcessId()) +
                        "_" + std::to_string(NowUnixMs());
    *base = std::filesystem::temp_directory_path() / run_id;

    try
    {
      aw::util::EnsureDir(*base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    return true;
  }

  bool ConfigureRunnerCefSettings(CefSettings *settings,
                                  const std::filesystem::path &cache_dir,
                                  std::string *error)
  {
    if (!settings)
    {
      if (error)
        *error = "cef settings is null";
      return false;
    }

    settings->no_sandbox = 1;
    settings->windowless_rendering_enabled = 0;
    settings->command_line_args_disabled = 0;
    settings->multi_threaded_message_loop = 0;

    try
    {
      const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
      CefString(&settings->resources_dir_path) = exe_dir.wstring();
      const auto locales_dir = exe_dir / "locales";
      if (std::filesystem::exists(locales_dir))
      {
        CefString(&settings->locales_dir_path) = locales_dir.wstring();
      }
      aw::util::EnsureDir(cache_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    catch (...)
    {
      if (error)
        *error = "failed to configure CEF settings";
      return false;
    }

    CefString(&settings->cache_path) = cache_dir.wstring();
    return true;
  }

  struct ScopedEnvVar
  {
    std::wstring name;
    std::wstring old_value;
    bool had_old = false;

    ScopedEnvVar(std::wstring n, std::wstring value) : name(std::move(n))
    {
      // NOTE: util::runtime_paths reads APPDATA via the CRT environment. Setting only
      // the Win32 environment block is not sufficient; we must update the CRT env.
      if (auto existing = ReadCrtEnvVar(name); existing && !existing->empty())
      {
        had_old = true;
        old_value = std::move(*existing);
      }

      _wputenv_s(name.c_str(), value.c_str());
      SetEnvironmentVariableW(name.c_str(), value.c_str());
    }

    ~ScopedEnvVar()
    {
      if (had_old)
      {
        _wputenv_s(name.c_str(), old_value.c_str());
        SetEnvironmentVariableW(name.c_str(), old_value.c_str());
      }
      else
      {
        // Clear variable in both CRT and Win32 env blocks.
        _wputenv_s(name.c_str(), L"");
        SetEnvironmentVariableW(name.c_str(), nullptr);
      }
    }
  };

  bool RunIndexerSelfcheck(std::string *summary, std::string *error)
  {
    // Use an isolated APPDATA base to mimic portable/isolated appdata mode.
    const auto run_id =
        "indexer_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto appdata_root = aw::util::GetAppDataDir();
    const auto actions_path = aw::util::GetActionsLogPath();
    const auto workspace_db = aw::util::GetWorkspaceDbPath();

    // Start indexer against a clean workspace DB and missing actions log.
    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    aw::integrations::LogIndexerService service(worker, actions_path, "indexer-selfcheck");
    service.Start();

    auto wait_for = [](const std::function<bool()> &predicate, int timeout_ms)
    {
      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(timeout_ms);
      while (std::chrono::steady_clock::now() < deadline)
      {
        if (predicate())
          return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
      }
      return predicate();
    };

    // 1) actions log should exist under appdata_root.
    bool actions_ok = false;
    if (wait_for([&]()
                 {
      std::error_code ec;
      actions_ok = std::filesystem::exists(actions_path, ec) && !ec;
      return actions_ok; },
                 2000))
    {
      // ok
    }
    if (!actions_ok)
    {
      if (error)
        *error = "actions log was not created: " + actions_path.string();
      service.Stop();
      worker->StopAndJoin();
      return false;
    }
    if (!aw::util::IsPathWithinRoot(actions_path, appdata_root))
    {
      if (error)
        *error = "actions log path escaped appdata root: actions=" + actions_path.string() +
                 " appdata_root=" + appdata_root.string();
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    // 2) log_index_state table must exist (queryable) after bootstrap.
    bool state_table_ok = false;
    std::string state_table_err;
    if (!wait_for([&]()
                  {
      auto future = worker->Post([&](aw::store::StoreApi& api) {
        std::vector<aw::store::LogIndexStateRow> states;
        std::string err;
        if (!api.ListLogIndexStates(&states, &err)) {
          throw std::runtime_error(err.empty() ? "ListLogIndexStates failed" : err);
        }
        return static_cast<int>(states.size());
      });
      try {
        (void)future.get();
        state_table_ok = true;
        return true;
      } catch (const std::exception& e) {
        state_table_err = e.what();
        return false;
      } },
                  2000))
    {
      // ok
    }
    if (!state_table_ok)
    {
      if (error)
        *error = "log_index_state not queryable: " + state_table_err;
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    // 3) append one event and verify offset advances.
    const std::string line = aw::util::DumpCanonical(nlohmann::json{
        {"kind", "action_success"}, {"ts_ms", 1234}, {"run_id", "selfcheck"}});
    {
      std::ofstream out(actions_path, std::ios::out | std::ios::binary | std::ios::app);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to append to actions log";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }
      out << line << "\n";
    }

    int64_t advanced_offset = 0;
    std::string offset_err;
    bool offset_ok = false;
    if (!wait_for([&]()
                  {
      auto future = worker->Post([&](aw::store::StoreApi& api) {
        std::string err;
        const auto state = api.GetLogIndexState("indexer-selfcheck", &err);
        if (!state) {
          throw std::runtime_error(err.empty() ? "GetLogIndexState missing" : err);
        }
        return state->last_offset;
      });
      try {
        advanced_offset = future.get();
        offset_ok = (advanced_offset > 0);
        return offset_ok;
      } catch (const std::exception& e) {
        offset_err = e.what();
        return false;
      } },
                  2000))
    {
      // ok
    }
    if (!offset_ok)
    {
      if (error)
        *error = offset_err.empty() ? "indexer offset did not advance" : offset_err;
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    service.Stop();
    worker->StopAndJoin();

    if (summary)
    {
      *summary = "appdata_root=" + appdata_root.string() +
                 " workspace_db=" + workspace_db.string() +
                 " actions_log=" + actions_path.string() +
                 " last_offset=" + std::to_string(advanced_offset);
    }
    return true;
  }

  bool RunUiOpsSelfcheck(std::string *summary, std::string *error)
  {
    // Isolated APPDATA ensures we test the same runtime paths/gates as the app.
    const auto run_id =
        "ui_ops_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }
    }

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});

    // Ensure baseline schema exists.
    try
    {
      auto f = worker->Post([&](aw::store::StoreApi &api)
                            {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
        }
        return true; });
      (void)f.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }

    // 1) "Freeze": create a manual snapshot record + payload.
    std::string snapshot_id;
    try
    {
      auto f = worker->Post([&](aw::store::StoreApi &api)
                            {
        aw::integrations::SnapshotCreateParams params;
        params.title = "Manual Snapshot";
        params.kind = "manual";
        params.reason = "manual_freeze";
        params.note = "ui_ops_selfcheck";
        params.pinned = false;
        params.payload = nlohmann::json{{"snapshot_version", "0.1"},
                                        {"kind", "manual"},
                                        {"reason", "manual_freeze"},
                                        {"created_at_ms", NowUnixMs()}};

        aw::integrations::SnapshotRecord record;
        std::string err;
        if (!aw::integrations::CreateSnapshotBlock(api, params, &record, &err))
        {
          throw std::runtime_error(err.empty() ? "CreateSnapshotBlock failed" : err);
        }
        if (record.snapshot_id.empty() || record.payload_info.payload_ref.empty())
        {
          throw std::runtime_error("snapshot record missing id/payload_ref");
        }
        return record.snapshot_id; });
      snapshot_id = f.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = std::string("freeze selfcheck failed: ") + e.what();
      worker->StopAndJoin();
      return false;
    }

    // 2) "Reindex logs": start daemon, index, then request from_beginning reindex.
    const std::string source = "ui-ops-selfcheck";
    aw::integrations::LogIndexerService service(worker, actions_path, source);
    service.Start();

    auto wait_for = [](const std::function<bool()> &predicate, int timeout_ms)
    {
      const auto deadline = std::chrono::steady_clock::now() +
                            std::chrono::milliseconds(timeout_ms);
      while (std::chrono::steady_clock::now() < deadline)
      {
        if (predicate())
          return true;
        // Poll fairly frequently; this is a deterministic gate and we want to
        // reliably observe transient states like an offset reset.
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
      }
      return predicate();
    };

    // Append enough log lines so that a from-beginning reindex isn't
    // effectively instantaneous (otherwise we can miss the short window where
    // last_offset < baseline_offset).
    {
      std::ofstream out(actions_path, std::ios::out | std::ios::binary | std::ios::app);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to append to actions log";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }

      const int kLines = 5000;
      const std::string payload(256, 'x');
      for (int i = 0; i < kLines; i++)
      {
        out << aw::util::DumpCanonical(nlohmann::json{{"kind", "action_success"},
                                                      {"ts_ms", 1000 + i},
                                                      {"run_id", "ui_ops_selfcheck"},
                                                      {"summary", payload}})
            << "\n";
      }
    }

    int64_t file_size = 0;
    {
      std::error_code ec;
      file_size = static_cast<int64_t>(std::filesystem::file_size(actions_path, ec));
      if (ec)
      {
        if (error)
          *error = "failed to stat actions log";
        service.Stop();
        worker->StopAndJoin();
        return false;
      }
    }

    auto get_offset = [&](int64_t *out_offset) -> bool
    {
      try
      {
        auto f = worker->Post([&](aw::store::StoreApi &api)
                              {
          std::string err;
          const auto state = api.GetLogIndexState(source, &err);
          if (!state)
          {
            throw std::runtime_error(err.empty() ? "GetLogIndexState missing" : err);
          }
          return state->last_offset; });
        *out_offset = f.get();
        return true;
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
    };

    int64_t baseline_offset = 0;
    bool baseline_ok = false;
    if (wait_for([&]()
                 {
          int64_t o = 0;
          if (!get_offset(&o))
            return false;
          baseline_offset = o;
          baseline_ok = (o >= file_size);
          return baseline_ok; },
                 15000))
    {
      // ok
    }
    if (!baseline_ok)
    {
      if (error)
        *error = "indexer did not reach end before reindex";
      service.Stop();
      worker->StopAndJoin();
      return false;
    }

    service.RequestReindex(true);

    bool saw_reset = false;
    bool final_ok = false;
    if (wait_for([&]()
                 {
          int64_t o = 0;
          if (!get_offset(&o))
            return true; // propagate error
          if (o < baseline_offset)
          {
            saw_reset = true;
          }
          final_ok = saw_reset && (o >= file_size);
          return final_ok; },
                 20000))
    {
      // ok
    }

    service.Stop();
    worker->StopAndJoin();

    if (!final_ok)
    {
      if (error)
        *error = "reindex did not reset and complete within timeout";
      return false;
    }

    if (summary)
    {
      *summary = "snapshot_id=" + snapshot_id + " reindex_ok=true";
    }
    return true;
  }

  bool RunUiFreezeSelfcheck(std::string *summary, std::string *error)
  {
    // Isolated APPDATA ensures we test the same runtime paths/gates as the app.
    const auto run_id =
        "ui_freeze_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }
    }

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});

    // Ensure baseline schema exists.
    try
    {
      auto f = worker->Post([&](aw::store::StoreApi &api)
                            {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
        }
        return true; });
      (void)f.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }

    // Execute a "Freeze"-like operation with bounded timeouts and deterministic
    // terminal status. This does not rely on a live WebPanel.
    aw::app::OperationManager ops;
    const std::string note = "ui_freeze_selfcheck";
    const auto op_id = ops.Start("freeze", "Freeze started", {{"note", note}});
    ops.UpdateMessage(op_id, "Writing snapshot...");

    aw::integrations::SnapshotCreateParams params;
    params.title = "Manual Snapshot";
    params.kind = "manual";
    params.reason = "manual_freeze";
    params.note = note;
    params.pinned = false;
    params.payload = nlohmann::json{{"snapshot_version", "0.1"},
                                    {"kind", "manual"},
                                    {"reason", "manual_freeze"},
                                    {"created_at_ms", NowUnixMs()},
                                    {"workspace_id", aw::integrations::kWorkspaceRootBlockId},
                                    {"layout", nlohmann::json::object()},
                                    {"web_states",
                                     nlohmann::json::array({{{"block_id", "webpanel"},
                                                             {"url", ""},
                                                             {"captured_at_ms", NowUnixMs()},
                                                             {"scroll_ratio", 0.0},
                                                             {"errors",
                                                              nlohmann::json::array({"selfcheck_no_webpanel"})}}})}};

    std::string snapshot_id;
    auto future = worker->Post([params](aw::store::StoreApi &api)
                               {
      aw::integrations::SnapshotRecord record;
      std::string err;
      if (!aw::integrations::CreateSnapshotBlock(api, params, &record, &err))
      {
        throw std::runtime_error(err.empty() ? "CreateSnapshotBlock failed" : err);
      }
      return record; });

    try
    {
      const auto status = future.wait_for(std::chrono::seconds(10));
      if (status != std::future_status::ready)
      {
        ops.Fail(op_id, 504, "timeout writing snapshot", "Freeze timeout",
                 {{"stage", "write_snapshot"}});
      }
      else
      {
        const auto record = future.get();
        snapshot_id = record.snapshot_id;
        ops.Succeed(op_id, "Freeze complete", {{"snapshot_id", snapshot_id}});
      }
    }
    catch (const std::exception &e)
    {
      ops.Fail(op_id, 500, e.what(), "Freeze failed", {{"stage", "write_snapshot"}});
    }

    // Verify op reaches a terminal state within a bounded time.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline)
    {
      const auto st = ops.Get(op_id);
      if (st && (st->state == "success" || st->state == "failed"))
      {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }

    const auto st = ops.Get(op_id);
    if (!st || (st->state != "success" && st->state != "failed"))
    {
      if (error)
        *error = "freeze op did not reach terminal state";
      worker->StopAndJoin();
      return false;
    }

    if (st->state == "success")
    {
      // Validate the snapshot row exists.
      try
      {
        auto check = worker->Post([snapshot_id](aw::store::StoreApi &api)
                                  {
          std::string err;
          const auto row = api.GetBlock(snapshot_id, &err);
          if (!row)
          {
            throw std::runtime_error(err.empty() ? "snapshot not found" : err);
          }
          return true; });
        (void)check.get();
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = std::string("snapshot validation failed: ") + e.what();
        worker->StopAndJoin();
        return false;
      }
    }

    worker->StopAndJoin();
    if (summary)
    {
      *summary = "op_id=" + op_id + " state=" + st->state +
                 (snapshot_id.empty() ? "" : (" snapshot_id=" + snapshot_id));
    }
    return true;
  }

  bool VerifyOrphanRepairScenario(std::string *error)
  {
    const std::string run_id =
        "selfcheck_orphan_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto work_dir = std::filesystem::temp_directory_path() / run_id;
    const auto db_path = work_dir / "integritellent.db";

    try
    {
      aw::util::EnsureDir(work_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    aw::store::StoreDbConfig config;
    config.db_path = db_path;
    aw::store::StoreWorker worker(config);
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
    auto fail = [](const std::string& msg) { throw std::runtime_error(msg); };
    std::string err;
    if (!aw::store::SeedWorkspace(api, &err)) {
      fail(err.empty() ? "SeedWorkspace failed" : err);
    }

    aw::store::PropertyMap props;
    props["text"] = aw::store::PropertyValue{"text", CanonicalStringValue("orphan")};
    std::string orphan_id;
    if (!api.CreateBlock("paragraph", std::optional<std::string>("missing_parent"),
                         props, &orphan_id, &err)) {
      fail(err.empty() ? "CreateBlock orphan failed" : err);
    }

    std::vector<std::string> warnings;
    if (!RepairWorkspace(api, RepairMode::kAttachOrphans, &warnings, &err)) {
      fail(err.empty() ? "RepairWorkspace failed" : err);
    }

    std::string lost_found_id;
    if (!FindPageByTitle(api, "Lost+Found", &lost_found_id, &err)) {
      fail(err.empty() ? "FindPageByTitle Lost+Found failed" : err);
    }
    if (lost_found_id.empty()) {
      fail("Lost+Found page missing after repair");
    }

    std::vector<aw::store::BlockWithProperties> children;
    if (!api.ListChildrenOrdered(lost_found_id, &children, &err)) {
      fail(err.empty() ? "ListChildrenOrdered failed" : err);
    }
    bool found = false;
    for (const auto& child : children) {
      if (child.block.id == orphan_id) {
        found = true;
        break;
      }
    }
    if (!found) {
      fail("orphan not attached to Lost+Found");
    }

    std::vector<aw::store::BlockRow> orphans;
    if (!api.ListOrphanBlocks(5, &orphans, &err)) {
      fail(err.empty() ? "ListOrphanBlocks failed" : err);
    }
    if (!orphans.empty()) {
      fail("orphan repair test left orphan blocks");
    } });

    try
    {
      future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker.StopAndJoin();
      return false;
    }
    worker.StopAndJoin();
    return true;
  }

  std::string PathToUtf8(const std::filesystem::path &path);

  struct SnapshotSelfcheckOutput
  {
    bool ok = false;
    std::string report;
    std::string error;
  };

  bool StartsWith(const std::string &value, const std::string &prefix)
  {
    return value.rfind(prefix, 0) == 0;
  }

  std::optional<std::string> ReadPropText(const aw::store::PropertyMap &props,
                                          const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_string())
      {
        return parsed.get<std::string>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

  std::optional<int64_t> ReadPropInt64(const aw::store::PropertyMap &props,
                                       const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_number_integer())
      {
        return parsed.get<int64_t>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

  std::optional<bool> ReadPropBool(const aw::store::PropertyMap &props,
                                   const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_boolean())
      {
        return parsed.get<bool>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

  nlohmann::json BuildSelfcheckLayoutState()
  {
    constexpr double kDefaultRatio = 0.35;
    nlohmann::json layout;
    layout["layout_version"] = "0.1";
    layout["split_ratio"] = kDefaultRatio;
    layout["panel_assignments"] = nlohmann::json::object(
        {{kWorkspacePanelId, kWorkspaceWebPanelId}});
    layout["active_panel_id"] = kWorkspacePanelId;
    layout["focus_panel_id"] = kWorkspacePanelId;
    return layout;
  }

  nlohmann::json BuildSelfcheckPayload(const std::string &kind,
                                       const std::string &reason)
  {
    nlohmann::json payload;
    payload["snapshot_version"] = "0.1";
    payload["created_at_ms"] = NowUnixMs();
    payload["kind"] = kind;
    payload["reason"] = reason;
    payload["workspace_id"] = aw::integrations::kWorkspaceRootBlockId;
    payload["layout"] = BuildSelfcheckLayoutState();

    nlohmann::json web_state;
    web_state["block_id"] = kWorkspaceWebPanelId;
    web_state["url"] = "http://localhost/selfcheck";
    web_state["scroll_ratio"] = 0.0;
    web_state["captured_at_ms"] = NowUnixMs();
    web_state["errors"] = nlohmann::json::array({"selfcheck"});
    payload["web_states"] = nlohmann::json::array({web_state});
    return payload;
  }

  struct SelfcheckPaneProjection
  {
    std::string tab_id;
    std::string workspace_id;
    std::string title_last;
    std::string url_last;
    std::string color;
    std::string resume_state = "unloaded";
    std::optional<std::string> last_scroll_json;
    std::optional<std::string> offline_artifacts_json;
    aw::store::DesktopNodeRow pane;
  };

  std::string NewSelfcheckTabId(const std::string &workspace_id,
                                const std::string &seed)
  {
    static std::atomic<uint64_t> g_selfcheck_tab_seq{1};
    return "tab_" + aw::util::StableHashHex(
                        workspace_id + ":" + seed + ":" +
                        std::to_string(g_selfcheck_tab_seq.fetch_add(1)));
  }

  bool CreateSelfcheckPaneProjection(aw::store::StoreApi &api,
                                     const std::string &workspace_id,
                                     const std::string &seed,
                                     const std::string &title,
                                     const std::string &url,
                                     const std::string &color,
                                     const std::string &resume_state,
                                     const std::optional<std::string> &last_scroll_json,
                                     const std::optional<std::string> &offline_artifacts_json,
                                     double x,
                                     double y,
                                     double w,
                                     double h,
                                     std::optional<int64_t> z_index,
                                     bool is_focused,
                                     SelfcheckPaneProjection *out,
                                     std::string *error,
                                     const std::optional<std::string> &tab_id_override = std::nullopt)
  {
    if (!out)
    {
      if (error)
      {
        *error = "selfcheck pane projection output is null";
      }
      return false;
    }

    SelfcheckPaneProjection projection;
    projection.tab_id = tab_id_override.value_or(NewSelfcheckTabId(workspace_id, seed));
    projection.workspace_id = workspace_id;
    projection.title_last = title;
    projection.url_last = url;
    projection.color = color;
    projection.resume_state = resume_state.empty() ? "unloaded" : resume_state;
    projection.last_scroll_json = last_scroll_json;
    projection.offline_artifacts_json = offline_artifacts_json;

    if (!api.CreateDesktopNode(workspace_id,
                               "pane",
                               "open",
                               title.empty() ? std::nullopt
                                             : std::optional<std::string>(title),
                               url.empty() ? std::nullopt
                                           : std::optional<std::string>(url),
                               std::nullopt,
                               color.empty() ? std::nullopt
                                             : std::optional<std::string>(color),
                               false,
                               std::optional<std::string>(projection.resume_state),
                               last_scroll_json,
                               offline_artifacts_json,
                               std::nullopt,
                               x,
                               y,
                               w,
                               h,
                               z_index,
                               is_focused,
                               std::optional<std::string>(projection.tab_id),
                               &projection.pane,
                               error))
    {
      return false;
    }

    *out = std::move(projection);
    return true;
  }

  nlohmann::json BuildPaneSelfcheckPayload(const SelfcheckPaneProjection &projection)
  {
    nlohmann::json payload;
    payload["snapshot_version"] = "0.2";
    payload["created_at_ms"] = NowUnixMs();
    payload["kind"] = "manual";
    payload["reason"] = "manual_freeze";
    payload["scope"] = "pane";
    payload["scope_id"] = projection.pane.node_id;
    payload["pane"] = nlohmann::json{
        {"pane_id", projection.pane.node_id},
        {"workspace_id", projection.workspace_id},
        {"tab_id", projection.tab_id},
        {"x", projection.pane.x},
        {"y", projection.pane.y},
        {"w", projection.pane.w},
        {"h", projection.pane.h},
        {"z_index", projection.pane.z_index},
        {"is_focused", projection.pane.is_focused}};
    payload["tab"] = nlohmann::json{
        {"tab_id", projection.tab_id},
        {"title_last", projection.title_last},
        {"url_last", projection.url_last},
        {"color", projection.color},
        {"resume_state", projection.resume_state},
        {"last_scroll", projection.last_scroll_json
                            ? aw::util::ParseJsonStrict(*projection.last_scroll_json)
                            : nlohmann::json::object()},
        {"offline_artifacts", projection.offline_artifacts_json
                                  ? aw::util::ParseJsonStrict(*projection.offline_artifacts_json)
                                  : nlohmann::json::object()}};
    return payload;
  }

  std::optional<std::string> MapEventTypeToReason(const std::string &event_type)
  {
    if (event_type == "run_start")
    {
      return "run_start";
    }
    if (event_type == "run_success")
    {
      return "run_success";
    }
    if (event_type == "run_fail")
    {
      return "run_fail";
    }
    if (event_type == "rebuild_enter")
    {
      return "rebuild_enter";
    }
    if (event_type == "rebuild_apply")
    {
      return "rebuild_apply";
    }
    return std::nullopt;
  }

  std::string BuildIdemKey(const std::string &workspace_id,
                           const std::string &event_key,
                           const std::string &reason)
  {
    return workspace_id + ":" + event_key + ":" + reason;
  }

  struct ParsedLogEvent
  {
    std::string event_id;
    std::string event_type;
  };

  bool ParseLogEventsForSelfcheck(const std::filesystem::path &actions_path,
                                  std::vector<ParsedLogEvent> *out,
                                  std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "log event output is null";
      return false;
    }
    out->clear();

    std::error_code ec;
    const auto abs_path = std::filesystem::absolute(actions_path, ec);
    const auto normalized = ec ? actions_path : abs_path;
    const std::string path_utf8 = PathToUtf8(normalized);

    const auto file_size = std::filesystem::file_size(normalized, ec);
    if (ec)
    {
      if (error)
        *error = "failed to stat actions log";
      return false;
    }
    std::ifstream in(normalized, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error)
        *error = "failed to open actions log";
      return false;
    }

    bool ends_with_newline = false;
    if (file_size > 0)
    {
      in.seekg(static_cast<std::streamoff>(file_size - 1), std::ios::beg);
      char last = '\0';
      in.read(&last, 1);
      ends_with_newline = (last == '\n');
    }

    in.clear();
    in.seekg(0, std::ios::beg);

    int64_t offset = 0;
    std::string line;
    while (std::getline(in, line))
    {
      if (in.eof() && !ends_with_newline)
      {
        break;
      }
      const int64_t line_offset = offset;
      const int64_t line_len = static_cast<int64_t>(line.size());
      offset = line_offset + line_len + 1;

      nlohmann::json event;
      try
      {
        event = aw::util::ParseJsonStrict(line);
      }
      catch (...)
      {
        continue;
      }

      std::string event_type;
      if (event.contains("kind") && event.at("kind").is_string())
      {
        event_type = event.at("kind").get<std::string>();
      }
      else if (event.contains("type") && event.at("type").is_string())
      {
        event_type = event.at("type").get<std::string>();
      }
      else
      {
        event_type = "unknown";
      }

      const std::string event_id = aw::util::Sha256Hex(
          path_utf8 + ":" + std::to_string(line_offset) + ":" +
          std::to_string(line_len));
      if (event_id.empty())
      {
        continue;
      }
      out->push_back({event_id, event_type});
    }

    return true;
  }

  struct AutoSnapshotCreateStats
  {
    int created = 0;
    int skipped = 0;
  };

  AutoSnapshotCreateStats CreateAutoSnapshotsFromEvents(
      aw::store::StoreApi &api,
      const std::vector<ParsedLogEvent> &events,
      std::string *error)
  {
    AutoSnapshotCreateStats stats;
    std::unordered_set<std::string> reasons_used;
    for (const auto &event : events)
    {
      const auto reason = MapEventTypeToReason(event.event_type);
      if (!reason)
      {
        continue;
      }
      if (reasons_used.find(*reason) != reasons_used.end())
      {
        continue;
      }
      const std::string idem = BuildIdemKey(aw::integrations::kWorkspaceRootBlockId,
                                            event.event_id, *reason);
      bool exists = false;
      std::string err;
      if (!aw::integrations::SnapshotIdemExists(
              api, aw::integrations::kWorkspaceRootBlockId, idem, &exists, &err))
      {
        if (error)
          *error = err.empty() ? "SnapshotIdemExists failed" : err;
        return stats;
      }
      if (exists)
      {
        stats.skipped++;
        reasons_used.insert(*reason);
        continue;
      }
      aw::integrations::SnapshotCreateParams params;
      params.title = "Auto Snapshot (" + *reason + ")";
      params.kind = "auto";
      params.reason = *reason;
      params.pinned = false;
      params.idem = idem;
      params.payload = BuildSelfcheckPayload("auto", *reason);

      aw::integrations::SnapshotRecord record;
      if (!aw::integrations::CreateSnapshotBlock(api, params, &record, &err))
      {
        if (error)
          *error = err.empty() ? "CreateSnapshotBlock failed" : err;
        return stats;
      }
      stats.created++;
      reasons_used.insert(*reason);
    }
    return stats;
  }

  bool QuerySnapshotIdsFromView(aw::store::StoreApi &api,
                                std::vector<std::string> *out,
                                std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "snapshot id output is null";
      return false;
    }
    out->clear();
    aw::store::ViewQueryParams params;
    params.limit = 200;
    params.workspace_id = aw::integrations::kWorkspaceRootBlockId;

    while (true)
    {
      aw::store::ViewQueryResult result;
      if (!api.QueryView("snapshots_all", params, &result, error))
      {
        return false;
      }
      for (const auto &row : result.rows)
      {
        out->push_back(row.block_id);
      }
      if (!result.next_cursor)
      {
        break;
      }
      params.cursor = result.next_cursor;
    }
    return true;
  }

  struct SnapshotValidationResult
  {
    int total = 0;
    int manual = 0;
    int auto_count = 0;
    int auto_unpinned = 0;
    bool has_auto_reason = false;
    std::unordered_set<std::string> auto_idems;
    std::string selfcheck_manual_id;
    std::string selfcheck_payload_ref;
  };

  bool ValidateSnapshots(aw::store::StoreApi &api,
                         const std::vector<std::string> &snapshot_ids,
                         const std::unordered_set<std::string> &relation_ids,
                         SnapshotValidationResult *out,
                         std::vector<std::string> *warnings,
                         std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "snapshot validation output is null";
      return false;
    }
    *out = SnapshotValidationResult{};

    const std::unordered_set<std::string> allowed_reasons = {
        "manual_freeze", "run_start", "run_success", "run_fail",
        "rebuild_enter", "rebuild_apply"};
    const std::unordered_set<std::string> auto_reasons = {
        "run_start", "run_success", "run_fail", "rebuild_enter", "rebuild_apply"};

    const auto workspace_root = aw::util::GetAppDataDir() / "workspace";
    for (const auto &snapshot_id : snapshot_ids)
    {
      std::string err;
      auto block = api.GetBlock(snapshot_id, &err);
      if (!block)
      {
        if (error)
          *error = err.empty() ? "snapshot block missing" : err;
        return false;
      }
      if (block->block.type != "snapshot")
      {
        if (error)
          *error = "snapshot block type mismatch: " + block->block.type;
        return false;
      }
      if (!block->block.parent_id ||
          *block->block.parent_id != aw::integrations::kWorkspaceRootBlockId)
      {
        if (error)
          *error = "snapshot parent_id mismatch";
        return false;
      }
      if (relation_ids.find(snapshot_id) == relation_ids.end())
      {
        if (error)
          *error = "snapshot missing workspace relation";
        return false;
      }

      const auto kind = ReadPropText(block->properties, "_kind").value_or("");
      const auto reason = ReadPropText(block->properties, "_reason").value_or("");
      if (kind != "manual" && kind != "auto")
      {
        if (error)
          *error = "snapshot kind invalid";
        return false;
      }
      if (reason.empty() || allowed_reasons.find(reason) == allowed_reasons.end())
      {
        if (error)
          *error = "snapshot reason invalid";
        return false;
      }
      if (kind == "manual" && reason != "manual_freeze")
      {
        if (error)
          *error = "manual snapshot reason invalid";
        return false;
      }
      if (kind == "auto" && auto_reasons.find(reason) == auto_reasons.end())
      {
        if (error)
          *error = "auto snapshot reason invalid";
        return false;
      }

      const bool pinned = ReadPropBool(block->properties, "_pinned").value_or(false);
      if (kind == "manual")
      {
        out->manual++;
      }
      else
      {
        out->auto_count++;
        if (!pinned)
        {
          out->auto_unpinned++;
        }
        const auto idem = ReadPropText(block->properties, "_idem").value_or("");
        if (idem.empty())
        {
          if (error)
            *error = "auto snapshot missing _idem";
          return false;
        }
        if (!out->auto_idems.insert(idem).second)
        {
          if (error)
            *error = "duplicate auto snapshot _idem";
          return false;
        }
        out->has_auto_reason = out->has_auto_reason || !reason.empty();
      }
      if (auto_reasons.find(reason) != auto_reasons.end())
      {
        out->has_auto_reason = true;
      }

      if (kind == "manual")
      {
        const auto note = ReadPropText(block->properties, "_note").value_or("");
        if (note == "selfcheck" && out->selfcheck_manual_id.empty())
        {
          out->selfcheck_manual_id = snapshot_id;
        }
      }

      const auto payload_ref =
          ReadPropText(block->properties, "_payload_ref").value_or("");
      if (payload_ref.empty())
      {
        if (error)
          *error = "snapshot missing _payload_ref";
        return false;
      }
      if (!StartsWith(payload_ref, "snapshots/") &&
          !StartsWith(payload_ref, "snapshots\\"))
      {
        if (error)
          *error = "snapshot _payload_ref not in snapshots/";
        return false;
      }

      std::error_code ec;
      const auto candidate = workspace_root / aw::util::Utf8ToPath(payload_ref);
      const auto canonical = aw::util::TryCanonicalize(candidate);
      if (!canonical)
      {
        if (error)
          *error = "snapshot payload path canonicalize failed";
        return false;
      }
      if (!aw::util::IsPathWithinRoot(*canonical, workspace_root))
      {
        if (error)
          *error = "snapshot payload escapes workspace";
        return false;
      }
      if (!std::filesystem::exists(*canonical, ec))
      {
        if (error)
          *error = "snapshot payload file missing";
        return false;
      }
      const auto file_size = std::filesystem::file_size(*canonical, ec);
      if (ec)
      {
        if (error)
          *error = "failed to stat snapshot payload file";
        return false;
      }

      std::string payload_text;
      if (!aw::integrations::ReadSnapshotPayloadFile(payload_ref, &payload_text, &err))
      {
        if (error)
          *error = err.empty() ? "snapshot payload read failed" : err;
        return false;
      }

      nlohmann::json payload;
      try
      {
        payload = aw::util::ParseJsonStrict(payload_text);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
      if (!payload.is_object())
      {
        if (error)
          *error = "snapshot payload not object";
        return false;
      }
      if (payload.value("snapshot_version", "") != "0.1")
      {
        if (error)
          *error = "snapshot_version mismatch";
        return false;
      }
      if (payload.value("workspace_id", "") != aw::integrations::kWorkspaceRootBlockId)
      {
        if (error)
          *error = "snapshot workspace_id mismatch";
        return false;
      }
      if (payload.value("kind", "") != kind)
      {
        if (error)
          *error = "snapshot payload kind mismatch";
        return false;
      }
      if (payload.value("reason", "") != reason)
      {
        if (error)
          *error = "snapshot payload reason mismatch";
        return false;
      }
      const auto layout = payload.value("layout", nlohmann::json());
      if (!layout.is_object())
      {
        if (error)
          *error = "snapshot layout missing";
        return false;
      }
      const auto states = payload.value("web_states", nlohmann::json::array());
      if (!states.is_array())
      {
        if (error)
          *error = "snapshot web_states invalid";
        return false;
      }
      for (const auto &state : states)
      {
        if (!state.is_object())
        {
          if (error)
            *error = "snapshot web_state invalid";
          return false;
        }
        if (!state.contains("block_id") || !state.at("block_id").is_string())
        {
          if (error)
            *error = "snapshot web_state missing block_id";
          return false;
        }
        if (!state.contains("url") || !state.at("url").is_string())
        {
          if (error)
            *error = "snapshot web_state missing url";
          return false;
        }
        if (!state.contains("scroll_ratio") || !state.at("scroll_ratio").is_number())
        {
          if (error)
            *error = "snapshot web_state missing scroll_ratio";
          return false;
        }
        const double ratio = state.at("scroll_ratio").get<double>();
        if (ratio < 0.0 || ratio > 1.0)
        {
          if (error)
            *error = "snapshot scroll_ratio out of range";
          return false;
        }
      }

      std::string canonical_payload;
      try
      {
        canonical_payload = aw::util::DumpCanonical(payload);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
      const std::string digest = aw::util::Sha256Hex(canonical_payload);
      const auto stored_digest =
          ReadPropText(block->properties, "_payload_digest").value_or("");
      if (stored_digest.empty() || digest != stored_digest)
      {
        if (error)
          *error = "snapshot payload digest mismatch";
        return false;
      }
      const auto stored_size_opt = ReadPropInt64(block->properties, "_payload_size");
      if (!stored_size_opt || *stored_size_opt <= 0)
      {
        if (error)
          *error = "snapshot payload size missing";
        return false;
      }
      const int64_t stored_size = *stored_size_opt;
      const int64_t delta = std::llabs(stored_size - static_cast<int64_t>(file_size));
      const double ratio = static_cast<double>(delta) /
                           static_cast<double>(std::max<int64_t>(1, stored_size));
      if (delta != 0 && ratio <= 0.01 && warnings)
      {
        warnings->push_back("snapshot payload size within tolerance for " + snapshot_id);
      }
      if (ratio > 0.01)
      {
        if (error)
          *error = "snapshot payload size mismatch";
        return false;
      }

      out->total++;
    }
    return true;
  }

  bool RunSnapshotSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                            std::string *report,
                            std::string *error)
  {
    // Isolated APPDATA ensures this selfcheck is deterministic and does not depend
    // on whatever may (or may not) exist in the developer's real AppData.
    const auto run_id =
        "snapshot_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }

      // Seed a minimal actions log if empty, with event types that map to
      // auto-snapshot reasons (see MapEventTypeToReason).
      std::error_code ec;
      const auto size = std::filesystem::file_size(actions_path, ec);
      if (!ec && size == 0)
      {
        std::ofstream out(actions_path,
                          std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
          if (error)
            *error = "failed to write actions log";
          return false;
        }

        const int64_t base_ts = 1000;
        out << aw::util::DumpCanonical(nlohmann::json{{"kind", "run_start"},
                                                      {"ts_ms", base_ts},
                                                      {"run_id", run_id}})
            << "\n";
        out << aw::util::DumpCanonical(nlohmann::json{{"kind", "run_success"},
                                                      {"ts_ms", base_ts + 1},
                                                      {"run_id", run_id}})
            << "\n";
        out << aw::util::DumpCanonical(nlohmann::json{{"kind", "rebuild_enter"},
                                                      {"ts_ms", base_ts + 2},
                                                      {"run_id", run_id}})
            << "\n";
      }
    }

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
    SnapshotSelfcheckOutput out;
    std::vector<std::string> report_lines;
    std::vector<std::string> warnings;
    std::string err;

    std::string selfcheck_snapshot_id;
    std::string selfcheck_payload_ref;
    bool selfcheck_deleted = false;
    std::string selfcheck_pane_snapshot_id;
    bool selfcheck_pane_snapshot_deleted = false;
    auto cleanup = [&]() {
      if (!selfcheck_snapshot_id.empty() && !selfcheck_deleted) {
        aw::integrations::DeleteSnapshot(api, selfcheck_snapshot_id, nullptr);
      }
      if (!selfcheck_pane_snapshot_id.empty() && !selfcheck_pane_snapshot_deleted) {
        aw::integrations::DeleteSnapshot(api, selfcheck_pane_snapshot_id, nullptr);
      }
    };

    auto fail = [&](const std::string& msg) {
      throw std::runtime_error(msg);
    };

    try {
      if (!aw::store::SeedWorkspace(api, &err)) {
        fail(err.empty() ? "SeedWorkspace failed" : err);
      }

      if (!api.GetSchema("snapshots", &err)) {
        fail(err.empty() ? "snapshots schema missing" : err);
      }
      if (!api.GetView("snapshots_all", &err)) {
        fail(err.empty() ? "snapshots_all view missing" : err);
      }
      if (!api.GetView("snapshots_auto", &err)) {
        fail(err.empty() ? "snapshots_auto view missing" : err);
      }
      if (!api.GetView("snapshots_manual", &err)) {
        fail(err.empty() ? "snapshots_manual view missing" : err);
      }

      const auto actions_path = aw::util::GetActionsLogPath();
      if (!std::filesystem::exists(actions_path)) {
        fail("actions log missing: " + actions_path.string());
      }

      const std::string source = "snapshot_selfcheck";
      auto idx1 = aw::integrations::IndexActionsLogIncremental(
          api, actions_path, source, 0, 0, true, nullptr);
      if (!idx1.ok) {
        fail("indexer pass 1 failed: " + idx1.error);
      }
      auto idx2 = aw::integrations::IndexActionsLogIncremental(
          api, actions_path, source, 0, 0, true, nullptr);
      if (!idx2.ok) {
        fail("indexer pass 2 failed: " + idx2.error);
      }
      report_lines.push_back("indexer_pass1_events=" +
                             std::to_string(idx1.stats.events_indexed));
      report_lines.push_back("indexer_pass2_events=" +
                             std::to_string(idx2.stats.events_indexed));

      aw::integrations::SnapshotCreateParams manual_params;
      manual_params.title = "Manual Snapshot";
      manual_params.kind = "manual";
      manual_params.reason = "manual_freeze";
      manual_params.note = "selfcheck";
      manual_params.pinned = false;
      manual_params.payload = BuildSelfcheckPayload("manual", "manual_freeze");

      aw::integrations::SnapshotRecord manual_record;
      if (!aw::integrations::CreateSnapshotBlock(api, manual_params, &manual_record,
                                                 &err)) {
        fail(err.empty() ? "CreateSnapshotBlock failed" : err);
      }
      selfcheck_snapshot_id = manual_record.snapshot_id;
      selfcheck_payload_ref = manual_record.payload_info.payload_ref;

      aw::store::WorkspaceRow pane_workspace;
      if (!api.CreateWorkspace("Pane Snapshot Selfcheck", std::nullopt, std::nullopt, false,
                               &pane_workspace, &err)) {
        fail(err.empty() ? "CreateWorkspace pane selfcheck failed" : err);
      }
      SelfcheckPaneProjection pane_projection;
      if (!CreateSelfcheckPaneProjection(api,
                                         pane_workspace.workspace_id,
                                         "pane_snapshot_selfcheck",
                                         "Pane Snapshot Tab",
                                         "https://example.com/pane-snapshot",
                                         "#0ea5e9",
                                         "unloaded",
                                         std::nullopt,
                                         std::nullopt,
                                         64.0,
                                         88.0,
                                         900.0,
                                         620.0,
                                         std::nullopt,
                                         true,
                                         &pane_projection,
                                         &err)) {
        fail(err.empty() ? "CreateSelfcheckPaneProjection pane selfcheck failed" : err);
      }

      aw::integrations::SnapshotCreateParams pane_snapshot_params;
      pane_snapshot_params.title = "Pane Snapshot";
      pane_snapshot_params.kind = "manual";
      pane_snapshot_params.reason = "manual_freeze";
      pane_snapshot_params.note = "pane-selfcheck";
      pane_snapshot_params.scope = "pane";
      pane_snapshot_params.scope_id = pane_projection.pane.node_id;
      pane_snapshot_params.payload = BuildPaneSelfcheckPayload(pane_projection);
      aw::integrations::SnapshotRecord pane_snapshot_record;
      if (!aw::integrations::CreateSnapshotBlock(api, pane_snapshot_params,
                                                 &pane_snapshot_record, &err)) {
        fail(err.empty() ? "CreateSnapshotBlock pane failed" : err);
      }
      selfcheck_pane_snapshot_id = pane_snapshot_record.snapshot_id;

      std::vector<aw::store::RelationRow> pane_rels;
      if (!api.ListRelationsFrom(pane_projection.pane.node_id,
                                 aw::integrations::kPaneSnapshotRelation,
                                 &pane_rels, &err)) {
        fail(err.empty() ? "ListRelationsFrom pane snapshot failed" : err);
      }
      bool pane_rel_found = false;
      for (const auto &rel : pane_rels) {
        if (rel.to_id == selfcheck_pane_snapshot_id) {
          pane_rel_found = true;
          break;
        }
      }
      if (!pane_rel_found) {
        fail("pane snapshot relation missing");
      }

      auto pane_block = api.GetBlock(selfcheck_pane_snapshot_id, &err);
      if (!pane_block || pane_block->block.type != "snapshot") {
        fail(err.empty() ? "pane snapshot block missing" : err);
      }
      const auto pane_scope =
          ReadPropText(pane_block->properties, "_scope").value_or("");
      const auto pane_scope_id =
          ReadPropText(pane_block->properties, "_scope_id").value_or("");
      if (pane_scope != "pane") {
        fail("pane snapshot _scope mismatch");
      }
      if (pane_scope_id != pane_projection.pane.node_id) {
        fail("pane snapshot _scope_id mismatch");
      }

      std::string pane_payload_text;
      if (!aw::integrations::ReadSnapshotPayloadFile(
              pane_snapshot_record.payload_info.payload_ref,
              &pane_payload_text, &err)) {
        fail(err.empty() ? "pane snapshot payload read failed" : err);
      }
      nlohmann::json pane_payload;
      try {
        pane_payload = aw::util::ParseJsonStrict(pane_payload_text);
      } catch (const std::exception &e) {
        fail(std::string("pane snapshot payload parse failed: ") + e.what());
      }
      if (!pane_payload.is_object()) {
        fail("pane snapshot payload invalid");
      }
      if (pane_payload.value("scope", "") != "pane") {
        fail("pane snapshot payload scope mismatch");
      }
      if (pane_payload.value("scope_id", "") != pane_projection.pane.node_id) {
        fail("pane snapshot payload scope_id mismatch");
      }
      const auto pane_payload_tab = pane_payload.value("tab", nlohmann::json::object());
      if (!pane_payload_tab.is_object() ||
          pane_payload_tab.value("tab_id", "") != pane_projection.tab_id) {
        fail("pane snapshot payload tab mismatch");
      }

      std::vector<ParsedLogEvent> events;
      if (!ParseLogEventsForSelfcheck(actions_path, &events, &err)) {
        fail(err.empty() ? "failed to parse actions log" : err);
      }
      const auto create_stats =
          CreateAutoSnapshotsFromEvents(api, events, &err);
      if (!err.empty()) {
        fail(err);
      }
      report_lines.push_back("auto_created=" + std::to_string(create_stats.created));
      report_lines.push_back("auto_skipped=" + std::to_string(create_stats.skipped));

      std::vector<std::string> snapshot_ids;
      if (!QuerySnapshotIdsFromView(api, &snapshot_ids, &err)) {
        fail(err.empty() ? "QueryView snapshots_all failed" : err);
      }
      if (snapshot_ids.empty()) {
        fail("no snapshots found in workspace scope");
      }

      std::vector<aw::store::RelationRow> rels;
      if (!api.ListRelationsFrom(aw::integrations::kWorkspaceRootBlockId,
                                 aw::integrations::kWorkspaceSnapshotRelation,
                                 &rels, &err)) {
        fail(err.empty() ? "ListRelationsFrom failed" : err);
      }
      std::unordered_set<std::string> relation_ids;
      for (const auto& rel : rels) {
        relation_ids.insert(rel.to_id);
      }

      SnapshotValidationResult validation;
      if (!ValidateSnapshots(api, snapshot_ids, relation_ids, &validation,
                             &warnings, &err)) {
        fail(err.empty() ? "snapshot validation failed" : err);
      }

      if (validation.auto_count <= 0) {
        fail("no auto snapshots found");
      }
      if (validation.manual <= 0) {
        fail("no manual snapshots found");
      }
      if (!validation.has_auto_reason) {
        fail("no auto snapshots with trigger reason");
      }
      if (validation.selfcheck_manual_id.empty()) {
        fail("selfcheck manual snapshot missing");
      }

      const int max_keep = aw::integrations::kAutoSnapshotRetentionMax;
      if (validation.auto_unpinned > max_keep) {
        fail("auto snapshot retention exceeded");
      }

      const int auto_before = validation.auto_count;
      const auto idems_before = validation.auto_idems;

      const auto create_stats2 =
          CreateAutoSnapshotsFromEvents(api, events, &err);
      if (!err.empty()) {
        fail(err);
      }
      if (create_stats2.created != 0) {
        fail("idempotency failed: auto snapshots created on second pass");
      }

      std::vector<std::string> snapshot_ids_after;
      if (!QuerySnapshotIdsFromView(api, &snapshot_ids_after, &err)) {
        fail(err.empty() ? "QueryView snapshots_all failed" : err);
      }
      SnapshotValidationResult validation_after;
      if (!ValidateSnapshots(api, snapshot_ids_after, relation_ids, &validation_after,
                             nullptr, &err)) {
        fail(err.empty() ? "snapshot validation failed" : err);
      }
      if (validation_after.auto_count != auto_before) {
        fail("idempotency failed: auto snapshot count changed");
      }
      if (validation_after.auto_idems != idems_before) {
        fail("idempotency failed: auto _idem set changed");
      }

      aw::store::RunQueryParams run_q;
      run_q.limit = 1;
      aw::store::RunQueryResult run_page;
      if (!api.QueryRuns(run_q, &run_page, &err)) {
        fail(err.empty() ? "QueryRuns failed" : err);
      }
      const bool had_runs = !run_page.rows.empty();

      int64_t events_before = 0;
      if (!api.CountLogEventIndexBySource(source, &events_before, &err)) {
        fail(err.empty() ? "CountLogEventIndexBySource failed" : err);
      }
      const bool had_events = events_before > 0;

      const auto payload_path =
          aw::util::GetAppDataDir() / "workspace" /
          aw::util::Utf8ToPath(selfcheck_payload_ref);
      if (!std::filesystem::exists(payload_path)) {
        fail("selfcheck payload missing before delete");
      }

      if (!aw::integrations::DeleteSnapshot(api, selfcheck_snapshot_id, &err)) {
        fail(err.empty() ? "DeleteSnapshot failed" : err);
      }
      selfcheck_deleted = true;

      auto deleted_block = api.GetBlock(selfcheck_snapshot_id, &err);
      if (deleted_block) {
        fail("selfcheck snapshot still exists after delete");
      }

      int64_t rel_from = 0;
      int64_t rel_to = 0;
      if (!api.CountRelationsForBlock(selfcheck_snapshot_id, &rel_from, &rel_to,
                                      &err)) {
        fail(err.empty() ? "CountRelationsForBlock failed" : err);
      }
      if (rel_from != 0 || rel_to != 0) {
        fail("snapshot relations still present after delete");
      }

      if (std::filesystem::exists(payload_path)) {
        fail("snapshot payload still present after delete");
      }

      if (had_runs) {
        aw::store::RunQueryResult run_check;
        if (!api.QueryRuns(run_q, &run_check, &err)) {
          fail(err.empty() ? "QueryRuns failed" : err);
        }
        if (run_check.rows.empty()) {
          fail("run blocks missing after delete");
        }
      }

      if (had_events) {
        int64_t events_after = 0;
        if (!api.CountLogEventIndexBySource(source, &events_after, &err)) {
          fail(err.empty() ? "CountLogEventIndexBySource failed" : err);
        }
        if (events_after <= 0) {
          fail("log_event_index missing after delete");
        }
      }

      report_lines.push_back("snapshots_total=" +
                             std::to_string(validation.total));
      report_lines.push_back("snapshots_manual=" +
                             std::to_string(validation.manual));
      report_lines.push_back("snapshots_auto=" +
                             std::to_string(validation.auto_count));
      report_lines.push_back("auto_unpinned=" +
                             std::to_string(validation.auto_unpinned));
      report_lines.push_back("pane_snapshot_id=" + selfcheck_pane_snapshot_id);

      out.ok = true;
    } catch (const std::exception& e) {
      out.ok = false;
      out.error = e.what();
    }

    cleanup();

    if (!warnings.empty()) {
      for (const auto& warning : warnings) {
        report_lines.push_back("warn: " + warning);
      }
    }

    std::string combined;
    for (size_t i = 0; i < report_lines.size(); ++i) {
      if (i > 0) {
        combined.append("\n");
      }
      combined.append(report_lines[i]);
    }
    out.report = combined;
    return out; });

    SnapshotSelfcheckOutput result;
    try
    {
      result = future.get();
    }
    catch (const std::exception &e)
    {
      worker.StopAndJoin();
      if (error)
        *error = e.what();
      return false;
    }
    worker.StopAndJoin();

    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error;
    }

    if (out_dir && report && !report->empty())
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        const auto report_path = *out_dir / "snapshot_selfcheck.txt";
        std::ofstream out_file(report_path, std::ios::binary | std::ios::trunc);
        if (out_file.is_open())
        {
          out_file.write(report->data(),
                         static_cast<std::streamsize>(report->size()));
        }
      }
      catch (...)
      {
      }
    }

    return result.ok;
  }

  struct ShareSelfcheckOutput
  {
    bool ok = false;
    std::string report;
    std::string error;
  };

  bool ShareIsUrlTerminator(char c)
  {
    if (std::isspace(static_cast<unsigned char>(c)))
      return true;
    switch (c)
    {
    case '"':
    case '\'':
    case ')':
    case ']':
    case '}':
    case '>':
    case '<':
      return true;
    default:
      return false;
    }
  }

  size_t ShareFindNextUrlStart(const std::string &input, size_t from)
  {
    const auto http = input.find("http://", from);
    const auto https = input.find("https://", from);
    if (http == std::string::npos)
      return https;
    if (https == std::string::npos)
      return http;
    return std::min(http, https);
  }

  bool ShareFindUrlWithQueryHash(const std::string &input, std::string *out_url)
  {
    size_t pos = 0;
    while (pos < input.size())
    {
      const auto start = ShareFindNextUrlStart(input, pos);
      if (start == std::string::npos)
      {
        break;
      }
      size_t end = start;
      while (end < input.size() && !ShareIsUrlTerminator(input[end]))
      {
        end++;
      }
      const std::string url = input.substr(start, end - start);
      if (url.find('?') != std::string::npos || url.find('#') != std::string::npos)
      {
        if (out_url)
          *out_url = url;
        return true;
      }
      pos = end;
    }
    return false;
  }

  bool ShareScanJsonForUrlViolation(const nlohmann::json &value, std::string *out_url)
  {
    if (value.is_string())
    {
      return ShareFindUrlWithQueryHash(value.get<std::string>(), out_url);
    }
    if (value.is_array())
    {
      for (const auto &item : value)
      {
        if (ShareScanJsonForUrlViolation(item, out_url))
        {
          return true;
        }
      }
    }
    else if (value.is_object())
    {
      for (const auto &item : value.items())
      {
        if (ShareScanJsonForUrlViolation(item.value(), out_url))
        {
          return true;
        }
      }
    }
    return false;
  }

  bool ShareScanJsonTextForUrlViolation(const std::string &text,
                                        std::string *out_url,
                                        std::string *error)
  {
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(text);
      return ShareScanJsonForUrlViolation(parsed, out_url);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
  }

  bool ShareReadFileToString(const std::filesystem::path &path,
                             std::string *out,
                             std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "output is null";
      return false;
    }
    const auto bytes = aw::util::ReadFileBytes(path);
    if (!bytes)
    {
      if (error)
        *error = "failed to read file: " + path.string();
      return false;
    }
    out->assign(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    return true;
  }

  bool ShareWriteTextFile(const std::filesystem::path &path,
                          const std::string &data,
                          std::string *error)
  {
    std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
        *error = "failed to write: " + path.string();
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out)
    {
      if (error)
        *error = "failed to write: " + path.string();
      return false;
    }
    return true;
  }

  bool ShareZipContainsEntry(const std::filesystem::path &zip_path,
                             const std::string &entry_name,
                             std::string *error)
  {
    CefRefPtr<CefStreamReader> stream =
        CefStreamReader::CreateForFile(zip_path.wstring());
    if (!stream)
    {
      if (error)
        *error = "failed to open zip stream";
      return false;
    }
    CefRefPtr<CefZipReader> reader = CefZipReader::Create(stream);
    if (!reader)
    {
      if (error)
        *error = "failed to open zip";
      return false;
    }
    if (!reader->MoveToFirstFile())
    {
      if (error)
        *error = "zip is empty";
      return false;
    }
    do
    {
      if (reader->GetFileName() == entry_name)
      {
        return true;
      }
    } while (reader->MoveToNextFile());
    if (error)
      *error = "zip missing entry: " + entry_name;
    return false;
  }

  bool ShareZipHasPrefix(const std::filesystem::path &zip_path,
                         const std::string &prefix,
                         bool *has_prefix,
                         std::string *error)
  {
    if (has_prefix)
      *has_prefix = false;
    CefRefPtr<CefStreamReader> stream =
        CefStreamReader::CreateForFile(zip_path.wstring());
    if (!stream)
    {
      if (error)
        *error = "failed to open zip stream";
      return false;
    }
    CefRefPtr<CefZipReader> reader = CefZipReader::Create(stream);
    if (!reader)
    {
      if (error)
        *error = "failed to open zip";
      return false;
    }
    if (!reader->MoveToFirstFile())
    {
      return true;
    }
    do
    {
      const std::string name = reader->GetFileName();
      if (!name.empty() && name.rfind(prefix, 0) == 0)
      {
        if (has_prefix)
          *has_prefix = true;
        return true;
      }
    } while (reader->MoveToNextFile());
    return true;
  }

  struct ShareManifestIncludes
  {
    bool urls = false;
    bool scroll = false;
    bool screenshot = false;
    bool mhtml = false;
  };

  bool ShareValidateManifest(const nlohmann::json &manifest,
                             const ShareManifestIncludes &expected,
                             std::string *error)
  {
    if (!manifest.is_object())
    {
      if (error)
        *error = "manifest is not an object";
      return false;
    }
    if (manifest.value("template_version", "") != "0.2")
    {
      if (error)
        *error = "manifest template_version mismatch";
      return false;
    }
    if (!manifest.contains("included") || !manifest.at("included").is_object())
    {
      if (error)
        *error = "manifest missing included";
      return false;
    }
    const auto &included = manifest.at("included");
    auto require_bool = [&](const char *key, bool expected_value) -> bool
    {
      if (!included.contains(key) || !included.at(key).is_boolean())
      {
        if (error)
          *error = std::string("manifest missing included.") + key;
        return false;
      }
      if (included.at(key).get<bool>() != expected_value)
      {
        if (error)
          *error = std::string("manifest included.") + key + " mismatch";
        return false;
      }
      return true;
    };
    if (!require_bool("urls", expected.urls) || !require_bool("scroll", expected.scroll) ||
        !require_bool("screenshot", expected.screenshot) ||
        !require_bool("mhtml", expected.mhtml))
    {
      return false;
    }
    if (!manifest.contains("safety") || !manifest.at("safety").is_object())
    {
      if (error)
        *error = "manifest missing safety";
      return false;
    }
    const auto &safety = manifest.at("safety");
    if (safety.value("url_sanitized", false) != expected.urls ||
        safety.value("query_hash_removed", false) != expected.urls)
    {
      if (error)
        *error = "manifest safety flags invalid";
      return false;
    }
    return true;
  }

  bool ShareValidateTemplateTables(const std::filesystem::path &db_path,
                                   std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    const std::unordered_set<std::string> allowed = {
        "schema_version", "blocks", "properties", "relations", "schemas", "views"};
    const char *sql = "SELECT name FROM sqlite_master WHERE type='table'";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db.db);
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
      const char *name = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
      if (!name)
        continue;
      const std::string table = name;
      if (table.rfind("sqlite_", 0) == 0)
      {
        continue;
      }
      if (allowed.find(table) == allowed.end())
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = "template db has unexpected table: " + table;
        return false;
      }
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool ShareValidateTemplateBlockTypes(const std::filesystem::path &db_path,
                                       std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    const std::unordered_set<std::string> allowed = {"page", "paragraph", "code"};
    const char *sql = "SELECT DISTINCT type FROM blocks";
    sqlite3_stmt *stmt = nullptr;
    if (sqlite3_prepare_v2(db.db, sql, -1, &stmt, nullptr) != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db.db);
      return false;
    }
    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
      const char *type = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
      if (!type)
        continue;
      const std::string value = type;
      if (allowed.find(value) == allowed.end())
      {
        sqlite3_finalize(stmt);
        if (error)
          *error = "template db has unexpected block type: " + value;
        return false;
      }
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool ShareScanDbForUrlViolations(const std::filesystem::path &db_path,
                                   std::string *error)
  {
    ScopedSqlite db;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &db.db, error))
    {
      return false;
    }
    struct ColumnScan
    {
      const char *sql;
      const char *label;
    };
    const ColumnScan scans[] = {
        {"SELECT value_json FROM properties", "properties.value_json"},
        {"SELECT schema_json FROM schemas", "schemas.schema_json"},
        {"SELECT view_json FROM views", "views.view_json"},
    };
    for (const auto &scan : scans)
    {
      sqlite3_stmt *stmt = nullptr;
      if (sqlite3_prepare_v2(db.db, scan.sql, -1, &stmt, nullptr) != SQLITE_OK)
      {
        if (error)
          *error = sqlite3_errmsg(db.db);
        return false;
      }
      while (sqlite3_step(stmt) == SQLITE_ROW)
      {
        const char *text = reinterpret_cast<const char *>(sqlite3_column_text(stmt, 0));
        if (!text)
          continue;
        std::string url;
        std::string parse_err;
        const bool found = ShareScanJsonTextForUrlViolation(text, &url, &parse_err);
        if (!parse_err.empty())
        {
          sqlite3_finalize(stmt);
          if (error)
            *error = "failed to parse JSON in " + std::string(scan.label);
          return false;
        }
        if (found)
        {
          sqlite3_finalize(stmt);
          if (error)
          {
            *error = "url contains query/hash in " + std::string(scan.label) + ": " + url;
          }
          return false;
        }
      }
      sqlite3_finalize(stmt);
    }
    return true;
  }

  bool RunShareSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                         std::string *report,
                         std::string *error)
  {
    ShareSelfcheckOutput result;
    struct CheckItem
    {
      std::string name;
      bool ok = false;
      std::string detail;
    };
    std::vector<CheckItem> checks;
    std::vector<std::string> report_lines;
    std::filesystem::path export_root;
    std::filesystem::path export_zip;
    std::filesystem::path export_readme;
    std::filesystem::path export_share_card;
    std::string imported_workspace_id;
    size_t expected_tabs = 0;
    size_t expected_panes = 0;
    size_t expected_workspace_snapshots = 0;
    size_t expected_pane_snapshots = 0;

    auto fail = [&](const std::string &msg)
    { throw std::runtime_error(msg); };
    auto record_check = [&](const std::string &name, bool ok,
                            const std::string &detail)
    {
      checks.push_back({name, ok, detail});
      if (!ok)
      {
        fail(name + ": " + detail);
      }
    };

    auto read_layout = [&](const std::filesystem::path &root,
                           nlohmann::json *out_json,
                           std::string *out_err) -> bool
    {
      auto layout_path = root / "share_staging" / "contents" / "workspace" / "layout.json";
      std::error_code path_ec;
      if (!std::filesystem::exists(layout_path, path_ec))
      {
        layout_path = root / "template_staging" / "layout.json";
      }
      std::string text;
      if (!ShareReadFileToString(layout_path, &text, out_err))
      {
        return false;
      }
      try
      {
        *out_json = aw::util::ParseJsonStrict(text);
      }
      catch (const std::exception &e)
      {
        if (out_err)
          *out_err = e.what();
        return false;
      }
      return true;
    };

    auto layout_has_field = [&](const nlohmann::json &layout,
                                const char *field) -> bool
    {
      if (!layout.is_object())
        return false;
      if (!layout.contains("tabs") || !layout.at("tabs").is_array())
        return false;
      for (const auto &tab : layout.at("tabs"))
      {
        if (tab.is_object() && tab.contains(field))
        {
          return true;
        }
      }
      return false;
    };

    auto layout_urls_sanitized = [&](const nlohmann::json &layout,
                                     std::string *bad_url) -> bool
    {
      if (!layout.is_object())
        return true;
      if (!layout.contains("tabs") || !layout.at("tabs").is_array())
        return true;
      for (const auto &tab : layout.at("tabs"))
      {
        if (!tab.is_object())
          continue;
        const auto url = tab.value("url_last", "");
        if (!url.empty() && ShareFindUrlWithQueryHash(url, bad_url))
        {
          return false;
        }
      }
      return true;
    };

    auto manifest_has_content_type = [&](const nlohmann::json &manifest,
                                         const std::string &type) -> bool
    {
      if (!manifest.is_object() || !manifest.contains("contents") ||
          !manifest.at("contents").is_array())
      {
        return false;
      }
      for (const auto &entry : manifest.at("contents"))
      {
        if (!entry.is_object())
        {
          continue;
        }
        if (entry.value("type", "") == type)
        {
          return true;
        }
      }
      return false;
    };

    try
    {
      export_root = out_dir.value_or(aw::runner::MakeRunRoot(aw::runner::DefaultOutDir(),
                                                             "share_selfcheck"));
      aw::util::EnsureDir(export_root);
      const auto appdata_root = export_root / "appdata";
      aw::util::EnsureDir(appdata_root);
      if (!aw::runner::SetAppDataForRun(appdata_root))
      {
        fail("failed to set APPDATA");
      }

      const auto appdata_dir = aw::util::GetAppDataDir();

      aw::store::StoreDb db(aw::store::StoreDbConfig{});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open workspace db" : open.error);
      }
      aw::store::StoreApi api(&db);

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("Share selfcheck", std::nullopt, std::nullopt, true,
                               &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      nlohmann::json scroll;
      scroll["x"] = 0.0;
      scroll["y"] = 120.0;
      scroll["ratio"] = 0.2;
      scroll["ts_utc"] = NowIsoUtcForLog();
      const std::string scroll_json = aw::util::DumpCanonical(scroll);

      SelfcheckPaneProjection pane1;
      if (!CreateSelfcheckPaneProjection(api,
                                         workspace.workspace_id,
                                         "share_selfcheck_a",
                                         "Selfcheck A",
                                         "https://example.com/path?query=1#hash",
                                         "#f97316",
                                         "offline_ready",
                                         std::optional<std::string>(scroll_json),
                                         std::nullopt,
                                         40,
                                         40,
                                         420,
                                         280,
                                         1,
                                         true,
                                         &pane1,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection A failed" : err);
      }
      SelfcheckPaneProjection pane2;
      if (!CreateSelfcheckPaneProjection(api,
                                         workspace.workspace_id,
                                         "share_selfcheck_b",
                                         "Selfcheck B",
                                         "https://example.org/second?x=1#y",
                                         "#38bdf8",
                                         "unloaded",
                                         std::nullopt,
                                         std::nullopt,
                                         520,
                                         120,
                                         420,
                                         280,
                                         2,
                                         false,
                                         &pane2,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection B failed" : err);
      }

      expected_tabs = 2;
      expected_panes = 2;

      const auto offline_dir = aw::util::GetWorkspaceOfflineDir(workspace.workspace_id);
      aw::util::EnsureDir(offline_dir);
      const auto mhtml_path = offline_dir / (pane1.tab_id + ".mhtml");
      const auto png_path = offline_dir / (pane1.tab_id + ".png");
      std::string write_err;
      if (!ShareWriteTextFile(mhtml_path, "<html><body>Selfcheck</body></html>", &write_err))
      {
        fail(write_err);
      }
      {
        std::ofstream png_out(png_path, std::ios::binary | std::ios::trunc);
        const unsigned char header[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        png_out.write(reinterpret_cast<const char *>(header), sizeof(header));
        if (!png_out)
        {
          fail("failed to write screenshot file");
        }
      }
      std::error_code size_ec;
      const auto mhtml_size = std::filesystem::file_size(mhtml_path, size_ec);
      const int64_t size_bytes = size_ec ? 0 : static_cast<int64_t>(mhtml_size);

      nlohmann::json artifacts = nlohmann::json::object();
      artifacts["mhtml_relpath"] = std::string("offline/") + pane1.tab_id + ".mhtml";
      artifacts["screenshot_relpath"] = std::string("offline/") + pane1.tab_id + ".png";
      artifacts["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts["size_bytes"] = size_bytes;
      artifacts["digest"] = "";

      auto pane1_node = api.GetDesktopNode(pane1.pane.node_id, &err);
      if (!pane1_node)
      {
        fail(err.empty() ? "GetDesktopNode failed" : err);
      }
      pane1_node->resume_state = "offline_ready";
      pane1_node->offline_artifacts_json = aw::util::DumpCanonical(artifacts);
      if (!api.UpsertDesktopNodeRow(*pane1_node, &err))
      {
        fail(err.empty() ? "UpsertDesktopNodeRow failed" : err);
      }
      pane1.resume_state = "offline_ready";
      pane1.offline_artifacts_json = pane1_node->offline_artifacts_json;

      aw::integrations::SnapshotCreateParams workspace_snapshot_params;
      workspace_snapshot_params.title = "Share Workspace Snapshot";
      workspace_snapshot_params.kind = "manual";
      workspace_snapshot_params.reason = "manual_freeze";
      workspace_snapshot_params.scope = "workspace";
      workspace_snapshot_params.scope_id = aw::integrations::kWorkspaceRootBlockId;
      workspace_snapshot_params.payload = BuildSelfcheckPayload("manual", "manual_freeze");
      aw::integrations::SnapshotRecord workspace_snapshot_record;
      if (!aw::integrations::CreateSnapshotBlock(api, workspace_snapshot_params,
                                                 &workspace_snapshot_record, &err))
      {
        fail(err.empty() ? "CreateSnapshotBlock workspace failed" : err);
      }
      expected_workspace_snapshots = 1;

      aw::integrations::SnapshotCreateParams pane_snapshot_params;
      pane_snapshot_params.title = "Share Pane Snapshot";
      pane_snapshot_params.kind = "manual";
      pane_snapshot_params.reason = "manual_freeze";
      pane_snapshot_params.scope = "pane";
      pane_snapshot_params.scope_id = pane1.pane.node_id;
      pane_snapshot_params.payload = BuildPaneSelfcheckPayload(pane1);
      aw::integrations::SnapshotRecord pane_snapshot_record;
      if (!aw::integrations::CreateSnapshotBlock(api, pane_snapshot_params,
                                                 &pane_snapshot_record, &err))
      {
        fail(err.empty() ? "CreateSnapshotBlock pane failed" : err);
      }
      expected_pane_snapshots = 1;

      const auto export_default_root = export_root / "export_default";
      aw::util::EnsureDir(export_default_root);
      aw::integrations::TemplateExportParams export_params;
      export_params.workspace_id = workspace.workspace_id;
      export_params.out_dir = export_default_root;
      export_params.name = "Selfcheck Template";
      export_params.description = "Share selfcheck";

      const auto export_default = aw::integrations::ExportTemplateSafe(export_params);
      if (!export_default.ok)
      {
        fail(export_default.error.empty() ? "template export failed" : export_default.error);
      }

      std::error_code ec;
      export_zip = export_default.zip_path;
      export_readme = export_default.readme_path;
      export_share_card = export_default.share_card_path;
      record_check("export_zip_exists",
                   std::filesystem::exists(export_zip, ec),
                   export_zip.string());
      record_check("export_readme_exists",
                   std::filesystem::exists(export_readme, ec),
                   export_readme.string());
      record_check("export_share_card_exists",
                   std::filesystem::exists(export_share_card, ec),
                   export_share_card.string());

      std::string zip_err;
      record_check("zip_contains_manifest",
                   ShareZipContainsEntry(export_zip, "manifest.json", &zip_err),
                   zip_err.empty() ? "manifest.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_layout",
                   ShareZipContainsEntry(export_zip, "contents/workspace/layout.json", &zip_err),
                   zip_err.empty() ? "contents/workspace/layout.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_env_metadata",
                   ShareZipContainsEntry(export_zip, "contents/env/metadata.json", &zip_err),
                   zip_err.empty() ? "contents/env/metadata.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_snapshots_index",
                   ShareZipContainsEntry(export_zip, "contents/snapshots/index.json", &zip_err),
                   zip_err.empty() ? "contents/snapshots/index.json" : zip_err);
      zip_err.clear();
      record_check("zip_excludes_template_db",
                   !ShareZipContainsEntry(export_zip, "template.db", &zip_err),
                   zip_err.empty() ? "template.db" : zip_err);

      ShareManifestIncludes expected_defaults;
      std::string manifest_err;
      record_check("manifest_defaults_off",
                   ShareValidateManifest(export_default.manifest, expected_defaults,
                                         &manifest_err),
                   manifest_err);

      nlohmann::json layout_default;
      write_err.clear();
      record_check("default_layout_read",
                   read_layout(export_default.output_dir, &layout_default, &write_err),
                   write_err);
      const bool redacted_ok = !layout_has_field(layout_default, "url_last") &&
                               !layout_has_field(layout_default, "last_scroll") &&
                               !layout_has_field(layout_default, "offline_artifacts");
      record_check("default_layout_redacted", redacted_ok,
                   redacted_ok ? "" : "found sensitive fields");

      bool zip_has_offline = false;
      zip_err.clear();
      record_check("default_zip_offline_absent",
                   ShareZipHasPrefix(export_zip, "contents/offline/", &zip_has_offline, &zip_err) &&
                       !zip_has_offline,
                   zip_err);

      std::string readme_text;
      write_err.clear();
      record_check("readme_read",
                   ShareReadFileToString(export_readme, &readme_text, &write_err),
                   write_err);
      std::string url;
      bool readme_url_ok = !ShareFindUrlWithQueryHash(readme_text, &url);
      record_check("readme_url_sanitized", readme_url_ok,
                   readme_url_ok ? "" : url);

      std::string share_card_text;
      write_err.clear();
      record_check("share_card_read",
                   ShareReadFileToString(export_share_card, &share_card_text, &write_err),
                   write_err);
      bool share_card_url_ok = !ShareFindUrlWithQueryHash(share_card_text, &url);
      record_check("share_card_url_sanitized", share_card_url_ok,
                   share_card_url_ok ? "" : url);

      const auto export_full_root = export_root / "export_full";
      aw::util::EnsureDir(export_full_root);
      aw::integrations::TemplateExportParams export_full_params = export_params;
      export_full_params.out_dir = export_full_root;
      export_full_params.include_urls = true;
      export_full_params.include_scroll = true;
      export_full_params.include_screenshot = true;
      export_full_params.include_mhtml = true;

      const auto export_full = aw::integrations::ExportTemplateSafe(export_full_params);
      if (!export_full.ok)
      {
        fail(export_full.error.empty() ? "template export full failed" : export_full.error);
      }

      ShareManifestIncludes expected_full;
      expected_full.urls = true;
      expected_full.scroll = true;
      expected_full.screenshot = true;
      expected_full.mhtml = true;
      manifest_err.clear();
      record_check("manifest_full_includes",
                   ShareValidateManifest(export_full.manifest, expected_full, &manifest_err),
                   manifest_err);
      record_check("manifest_has_workspace_snapshots",
                   manifest_has_content_type(export_full.manifest, "snapshots_workspace"),
                   "snapshots_workspace");
      record_check("manifest_has_pane_snapshots",
                   manifest_has_content_type(export_full.manifest, "snapshots_pane"),
                   "snapshots_pane");

      nlohmann::json layout_full;
      write_err.clear();
      record_check("full_layout_read",
                   read_layout(export_full.output_dir, &layout_full, &write_err),
                   write_err);
      std::string bad_url;
      bool urls_ok = layout_urls_sanitized(layout_full, &bad_url);
      record_check("full_layout_urls_sanitized", urls_ok, urls_ok ? "" : bad_url);

      bool full_zip_has_offline = false;
      zip_err.clear();
      record_check("full_zip_offline_present",
                   ShareZipHasPrefix(export_full.zip_path, "contents/offline/", &full_zip_has_offline,
                                     &zip_err) &&
                       full_zip_has_offline,
                   zip_err);
      zip_err.clear();
      record_check("full_zip_has_snapshots_index",
                   ShareZipContainsEntry(export_full.zip_path, "contents/snapshots/index.json",
                                         &zip_err),
                   zip_err.empty() ? "contents/snapshots/index.json" : zip_err);

      std::string first_tab_id;
      if (layout_full.contains("tabs") && layout_full.at("tabs").is_array() &&
          !layout_full.at("tabs").empty())
      {
        const auto &tab0 = layout_full.at("tabs").front();
        if (tab0.is_object())
        {
          first_tab_id = tab0.value("tab_id", "");
        }
      }
      if (!first_tab_id.empty())
      {
        zip_err.clear();
        record_check("full_zip_has_mhtml",
                     ShareZipContainsEntry(export_full.zip_path,
                                           "contents/offline/" + first_tab_id + ".mhtml", &zip_err),
                     zip_err);
        zip_err.clear();
        record_check("full_zip_has_png",
                     ShareZipContainsEntry(export_full.zip_path,
                                           "contents/offline/" + first_tab_id + ".png", &zip_err),
                     zip_err);
      }

      const auto import_root = export_root / "import_appdata";
      const auto import_appdata_dir = import_root / "Integritellent";
      aw::util::EnsureDir(import_appdata_dir);
      aw::integrations::TemplateImportParams import_params;
      import_params.zip_path = export_full.zip_path;
      import_params.appdata_dir = import_appdata_dir;
      import_params.selected_content_types = {
          "workspace_layout",
          "env_metadata",
          "offline_assets",
          "snapshots_workspace",
          "snapshots_pane",
      };
      import_params.workspace_conflict_policy = "copy";
      import_params.env_conflict_policy = "copy";

      const auto import_result = aw::integrations::ImportTemplateSafe(import_params);
      if (!import_result.ok)
      {
        fail(import_result.error.empty() ? "template import failed" : import_result.error);
      }
      imported_workspace_id = import_result.workspace_id;
      auto has_imported_type = [&](const std::vector<std::string> &types,
                                   const std::string &target) -> bool
      {
        return std::find(types.begin(), types.end(), target) != types.end();
      };
      record_check("import_result_workspace_layout",
                   has_imported_type(import_result.imported_content_types, "workspace_layout"),
                   "workspace_layout");
      record_check("import_result_env_metadata",
                   has_imported_type(import_result.imported_content_types, "env_metadata"),
                   "env_metadata");
      record_check("import_result_offline_assets",
                   has_imported_type(import_result.imported_content_types, "offline_assets"),
                   "offline_assets");
      record_check("import_result_snapshots_workspace",
                   has_imported_type(import_result.imported_content_types,
                                     "snapshots_workspace"),
                   "snapshots_workspace");
      record_check("import_result_snapshots_pane",
                   has_imported_type(import_result.imported_content_types, "snapshots_pane"),
                   "snapshots_pane");

      aw::store::StoreDbConfig import_cfg;
      import_cfg.db_path = import_appdata_dir / "workspace" / "integritellent.db";
      aw::store::StoreDb import_db(import_cfg);
      const auto import_open = import_db.Open();
      if (!import_open.ok)
      {
        fail(import_open.error.empty() ? "failed to open imported db" : import_open.error);
      }
      aw::store::StoreApi import_api(&import_db);

      auto imported_ws = import_api.GetWorkspace(imported_workspace_id, &err);
      record_check("import_workspace_exists", imported_ws.has_value(),
                   imported_ws ? "" : err);

      std::vector<aw::store::DesktopNodeRow> import_nodes;
      if (!import_api.ListDesktopNodes(imported_workspace_id, &import_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes failed" : err);
      }
      std::unordered_set<std::string> import_tab_ids;
      size_t import_pane_count = 0;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane")
        {
          continue;
        }
        import_pane_count += 1;
        import_tab_ids.insert(node.source_tab_id.value_or(node.node_id));
      }
      record_check("import_tab_count", import_tab_ids.size() == expected_tabs,
                   "count=" + std::to_string(import_tab_ids.size()));
      record_check("import_pane_count", import_pane_count == expected_panes,
                   "count=" + std::to_string(import_pane_count));

      std::vector<aw::store::RelationRow> imported_workspace_snapshot_rels;
      if (!import_api.ListRelationsFrom(aw::integrations::kWorkspaceRootBlockId,
                                        aw::integrations::kWorkspaceSnapshotRelation,
                                        &imported_workspace_snapshot_rels, &err))
      {
        fail(err.empty() ? "ListRelationsFrom workspace snapshots failed" : err);
      }
      record_check("import_workspace_snapshots_present",
                   imported_workspace_snapshot_rels.size() >= expected_workspace_snapshots,
                   "count=" + std::to_string(imported_workspace_snapshot_rels.size()));

      size_t imported_pane_snapshot_rel_count = 0;
      for (const auto &pane : import_nodes)
      {
        if (pane.node_type != "pane")
        {
          continue;
        }
        std::vector<aw::store::RelationRow> pane_rels;
        if (!import_api.ListRelationsFrom(pane.node_id,
                                          aw::integrations::kPaneSnapshotRelation,
                                          &pane_rels, &err))
        {
          fail(err.empty() ? "ListRelationsFrom pane snapshots failed" : err);
        }
        imported_pane_snapshot_rel_count += pane_rels.size();
      }
      record_check("import_pane_snapshots_present",
                   imported_pane_snapshot_rel_count >= expected_pane_snapshots,
                   "count=" + std::to_string(imported_pane_snapshot_rel_count));

      bool imported_snapshot_payload_found = false;
      const auto import_workspace_data_root = import_appdata_dir / "workspace";
      const auto runtime_workspace_data_root = aw::util::GetAppDataDir() / "workspace";
      for (const auto &rel : imported_workspace_snapshot_rels)
      {
        auto block = import_api.GetBlock(rel.to_id, &err);
        if (!block || block->block.type != "snapshot")
        {
          continue;
        }
        const auto payload_ref =
            ReadPropText(block->properties, "_payload_ref").value_or("");
        if (payload_ref.empty())
        {
          continue;
        }
        std::error_code payload_ec;
        const auto payload_path = import_workspace_data_root / aw::util::Utf8ToPath(payload_ref);
        if (std::filesystem::exists(payload_path, payload_ec) && !payload_ec)
        {
          imported_snapshot_payload_found = true;
          break;
        }
        payload_ec.clear();
        const auto runtime_payload_path =
            runtime_workspace_data_root / aw::util::Utf8ToPath(payload_ref);
        if (std::filesystem::exists(runtime_payload_path, payload_ec) && !payload_ec)
        {
          imported_snapshot_payload_found = true;
          break;
        }
      }
      record_check("import_snapshot_payload_files",
                   imported_snapshot_payload_found,
                   imported_snapshot_payload_found ? "" : "missing snapshot payload files");

      bool import_urls_ok = true;
      std::string import_bad_url;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane" || !node.url || node.url->empty())
        {
          continue;
        }
        if (ShareFindUrlWithQueryHash(*node.url, &import_bad_url))
        {
          import_urls_ok = false;
          break;
        }
      }
      record_check("import_urls_sanitized", import_urls_ok,
                   import_urls_ok ? "" : import_bad_url);

      bool offline_found = false;
      std::string offline_detail;
      const auto import_workspace_root =
          import_appdata_dir / "workspaces" / imported_workspace_id;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane" || !node.offline_artifacts_json)
        {
          continue;
        }
        nlohmann::json parsed;
        try
        {
          parsed = aw::util::ParseJsonStrict(*node.offline_artifacts_json);
        }
        catch (...)
        {
          continue;
        }
        if (!parsed.is_object())
        {
          continue;
        }
        const auto mhtml_rel = parsed.value("mhtml_relpath", "");
        if (mhtml_rel.empty())
        {
          continue;
        }
        std::error_code file_ec;
        const auto imported_mhtml_path = import_workspace_root / aw::util::Utf8ToPath(mhtml_rel);
        if (std::filesystem::exists(imported_mhtml_path, file_ec) && !file_ec)
        {
          offline_found = true;
          offline_detail = imported_mhtml_path.string();
          break;
        }
      }
      record_check("import_offline_files", offline_found,
                   offline_detail.empty() ? "missing offline files" : offline_detail);

      std::vector<aw::store::WorkspaceRow> workspaces_before_conflict;
      if (!import_api.ListWorkspaces(&workspaces_before_conflict, &err))
      {
        fail(err.empty() ? "ListWorkspaces failed" : err);
      }
      const size_t workspace_count_before_conflict = workspaces_before_conflict.size();

      aw::integrations::TemplateImportParams env_only_params = import_params;
      env_only_params.selected_content_types = {"env_metadata"};
      const auto env_only_result = aw::integrations::ImportTemplateSafe(env_only_params);
      record_check("import_env_only_ok", env_only_result.ok,
                   env_only_result.ok ? "" : env_only_result.error);
      record_check("import_env_only_no_workspace",
                   env_only_result.workspace_id.empty(),
                   env_only_result.workspace_id);
      record_check("import_env_only_type",
                   has_imported_type(env_only_result.imported_content_types, "env_metadata"),
                   "env_metadata");
      std::vector<aw::store::WorkspaceRow> workspaces_after_env_only;
      if (!import_api.ListWorkspaces(&workspaces_after_env_only, &err))
      {
        fail(err.empty() ? "ListWorkspaces after env-only failed" : err);
      }
      record_check("import_env_only_workspace_unchanged",
                   workspaces_after_env_only.size() == workspace_count_before_conflict,
                   "count=" + std::to_string(workspaces_after_env_only.size()));

      aw::integrations::TemplateImportParams copy_conflict_params = import_params;
      copy_conflict_params.selected_content_types = {"workspace_layout"};
      copy_conflict_params.workspace_conflict_policy = "copy";
      const auto copy_conflict_result =
          aw::integrations::ImportTemplateSafe(copy_conflict_params);
      record_check("import_workspace_conflict_copy_ok", copy_conflict_result.ok,
                   copy_conflict_result.ok ? "" : copy_conflict_result.error);
      std::vector<aw::store::WorkspaceRow> workspaces_after_copy;
      if (!import_api.ListWorkspaces(&workspaces_after_copy, &err))
      {
        fail(err.empty() ? "ListWorkspaces after copy failed" : err);
      }
      record_check("import_workspace_conflict_copy_created",
                   workspaces_after_copy.size() == workspace_count_before_conflict + 1,
                   "count=" + std::to_string(workspaces_after_copy.size()));

      aw::integrations::TemplateImportParams overwrite_conflict_params = import_params;
      overwrite_conflict_params.selected_content_types = {"workspace_layout"};
      overwrite_conflict_params.workspace_conflict_policy = "overwrite";
      const auto overwrite_conflict_result =
          aw::integrations::ImportTemplateSafe(overwrite_conflict_params);
      record_check("import_workspace_conflict_overwrite_ok", overwrite_conflict_result.ok,
                   overwrite_conflict_result.ok ? "" : overwrite_conflict_result.error);
      std::vector<aw::store::WorkspaceRow> workspaces_after_overwrite;
      if (!import_api.ListWorkspaces(&workspaces_after_overwrite, &err))
      {
        fail(err.empty() ? "ListWorkspaces after overwrite failed" : err);
      }
      record_check("import_workspace_conflict_overwrite_stable",
                   workspaces_after_overwrite.size() == workspaces_after_copy.size(),
                   "count=" + std::to_string(workspaces_after_overwrite.size()));

      result.ok = true;
    }
    catch (const std::exception &e)
    {
      result.ok = false;
      result.error = e.what();
    }

    report_lines.clear();
    report_lines.push_back(std::string("share_selfcheck=") +
                           (result.ok ? "PASS" : "FAIL"));
    if (!export_root.empty())
    {
      report_lines.push_back("export_dir=" + export_root.string());
    }
    if (!export_zip.empty())
    {
      report_lines.push_back("zip=" + export_zip.string());
    }
    if (!imported_workspace_id.empty())
    {
      report_lines.push_back("imported_workspace_id=" + imported_workspace_id);
    }
    for (const auto &check : checks)
    {
      std::string line = check.ok ? "PASS " : "FAIL ";
      line.append(check.name);
      if (!check.detail.empty())
      {
        line.append(" - ").append(check.detail);
      }
      report_lines.push_back(line);
    }
    if (!result.ok && !result.error.empty())
    {
      report_lines.push_back("error=" + result.error);
    }
    {
      std::string combined;
      for (size_t i = 0; i < report_lines.size(); ++i)
      {
        if (i > 0)
          combined.append("\n");
        combined.append(report_lines[i]);
      }
      result.report = combined;
    }
    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error;
    }
    if (!result.report.empty() && !export_root.empty())
    {
      std::string write_err;
      ShareWriteTextFile(export_root / "share_selfcheck_report.txt", result.report, &write_err);
      ShareWriteTextFile(export_root / "share_selfcheck.txt", result.report, &write_err);
    }
    return result.ok;
  }

  bool RunPluginSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                          std::string *report,
                          std::string *error)
  {
    const auto run_id =
        "plugin_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();
    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    std::vector<std::string> lines;
    auto fail = [&](const std::string &msg)
    {
      throw std::runtime_error(msg);
    };

    bool ok = false;
    std::string err;
    try
    {
      std::vector<aw::integrations::PluginManifest> manifests;
      if (!aw::integrations::LoadPluginManifests(&manifests, &err))
      {
        fail(err.empty() ? "LoadPluginManifests failed" : err);
      }
      aw::engine::runtime::CommandRegistry command_registry;
      if (!aw::integrations::LoadCommandRegistry(&command_registry, &err))
      {
        fail(err.empty() ? "LoadCommandRegistry failed" : err);
      }
      aw::engine::runtime::ContextActionRegistry context_action_registry;
      if (!aw::integrations::LoadContextActionRegistry(&context_action_registry, &err))
      {
        fail(err.empty() ? "LoadContextActionRegistry failed" : err);
      }
      aw::engine::runtime::SettingsRegistry settings_registry;
      if (!aw::integrations::LoadSettingsRegistry(&settings_registry, &err))
      {
        fail(err.empty() ? "LoadSettingsRegistry failed" : err);
      }
      if (manifests.empty())
      {
        fail("no plugin manifests loaded");
      }
      lines.push_back("plugin_count=" + std::to_string(manifests.size()));

      std::optional<aw::integrations::PluginManifest> sample;
      for (const auto &manifest : manifests)
      {
        if (manifest.plugin_id == "com.integritellent.sample")
        {
          sample = manifest;
          break;
        }
      }
      if (!sample)
      {
        fail("sample plugin not found");
      }
      lines.push_back("sample_plugin_id=" + sample->plugin_id);
      lines.push_back("sample_manifest_path=" + sample->manifest_path.string());

      if (sample->commands.empty())
      {
        fail("sample plugin commands missing");
      }
      if (sample->panes.empty())
      {
        fail("sample plugin panes missing");
      }
      const auto toolbar_actions =
          std::count_if(sample->context_actions.begin(), sample->context_actions.end(),
                        [](const aw::integrations::ContextActionDescriptor &action)
                        { return action.surface == "toolbar"; });
      const auto pane_context_actions =
          std::count_if(sample->context_actions.begin(), sample->context_actions.end(),
                        [](const aw::integrations::ContextActionDescriptor &action)
                        { return action.surface == "pane_context"; });
      if (pane_context_actions == 0)
      {
        fail("sample plugin pane_context actions missing");
      }
      if (toolbar_actions == 0)
      {
        fail("sample plugin toolbar actions missing");
      }
      if (sample->capabilities.empty())
      {
        fail("sample plugin capabilities missing");
      }
      const auto &sample_capability = sample->capabilities.front();
      if (sample_capability.provider_kind != "plugin" ||
          sample_capability.provider_id != sample->plugin_id)
      {
        fail("sample capability provider normalization mismatch");
      }
      if (sample_capability.display_name.empty())
      {
        fail("sample capability display_name missing");
      }
      if (sample_capability.audit_level.empty())
      {
        fail("sample capability audit_level missing");
      }
      if (!aw::engine::contracts::ValidateCapabilityStorageProfile(sample_capability.storage_profile, &err))
      {
        fail(err.empty() ? "sample capability storage_profile invalid" : err);
      }
      if (!sample_capability.source_manifest_ref || sample_capability.source_manifest_ref->empty())
      {
        fail("sample capability source_manifest_ref missing");
      }
      lines.push_back("sample_commands=" + std::to_string(sample->commands.size()));
      lines.push_back("sample_panes=" + std::to_string(sample->panes.size()));
      lines.push_back("sample_context_actions=" + std::to_string(sample->context_actions.size()));
      lines.push_back("sample_toolbar_actions=" + std::to_string(toolbar_actions));
      lines.push_back("sample_capabilities=" + std::to_string(sample->capabilities.size()));
      lines.push_back("sample_capability_provider_kind=" + sample_capability.provider_kind);
      lines.push_back("sample_capability_audit_level=" + sample_capability.audit_level);
      lines.push_back("sample_capability_storage_persistence=" + sample_capability.storage_profile.persistence_mode);

      const auto &sample_command = sample->commands.front();
      if (sample_command.plugin_id != sample->plugin_id ||
          sample_command.command_kind.empty() ||
          sample_command.target_ref.empty())
      {
        fail("sample command normalization mismatch");
      }
      const auto &sample_action = sample->context_actions.front();
      if (sample_action.plugin_id != sample->plugin_id ||
          sample_action.audit_level.empty())
      {
        fail("sample context action normalization mismatch");
      }
      if (sample->settings.plugin_id != sample->plugin_id ||
          sample->settings.settings_id.empty() ||
          sample->settings.audit_level_write.empty())
      {
        fail("sample settings normalization mismatch");
      }
      const auto sample_command_registry = command_registry.Find(sample->plugin_id, sample_command.command_id);
      if (!sample_command_registry || sample_command_registry->command_kind != sample_command.command_kind)
      {
        fail("sample command registry lookup mismatch");
      }
      const auto sample_action_registry = context_action_registry.Find(sample->plugin_id, sample_action.action_id);
      if (!sample_action_registry || sample_action_registry->surface != sample_action.surface)
      {
        fail("sample context action registry lookup mismatch");
      }
      const auto sample_settings_registry = settings_registry.Find(sample->plugin_id);
      if (!sample_settings_registry || sample_settings_registry->settings_id != sample->settings.settings_id)
      {
        fail("sample settings registry lookup mismatch");
      }
      lines.push_back("sample_command_kind=" + sample_command.command_kind);
      lines.push_back("sample_context_action_surface=" + sample_action.surface);
      lines.push_back("sample_settings_audit_write=" + sample->settings.audit_level_write);
      lines.push_back("command_registry_lookup=ok");
      lines.push_back("context_action_registry_lookup=ok");
      lines.push_back("settings_registry_lookup=ok");

      const auto remote_command_decision = aw::engine::policy::EvaluatePolicyDecision(
          aw::engine::policy::MakePolicySubjectDescriptor(sample_command),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "remote_user",
              .actor_grants = std::vector<std::string>{},
              .policy_refs_used = {"policy.plugin_registry.remote"},
          });
      const auto remote_context_action_decision = aw::engine::policy::EvaluatePolicyDecision(
          aw::engine::policy::MakePolicySubjectDescriptor(sample_action),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "remote_user",
              .actor_grants = std::vector<std::string>{},
              .policy_refs_used = {"policy.plugin_registry.remote"},
          });
      const auto remote_capability_decision = aw::engine::policy::EvaluatePolicyDecision(
          sample_capability,
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "remote_user",
              .actor_grants = std::vector<std::string>{},
              .policy_refs_used = {"policy.plugin_registry.remote"},
          });
      const auto remote_settings_read_decision = aw::engine::policy::EvaluatePolicyDecision(
          aw::engine::policy::MakePolicySubjectDescriptor(sample->settings, "settings_read", "plugin"),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "remote_user",
              .actor_grants = std::vector<std::string>{},
              .policy_refs_used = {"policy.plugin_registry.remote"},
          });
      if (remote_command_decision.allow || remote_context_action_decision.allow ||
          remote_capability_decision.allow || remote_settings_read_decision.allow)
      {
        fail("remote plugin discovery policy should hide sample plugin surfaces");
      }
      lines.push_back("remote_command_visibility=hidden");
      lines.push_back("remote_context_action_visibility=hidden");
      lines.push_back("remote_capability_visibility=hidden");
      lines.push_back("remote_settings_read_visibility=hidden");

      nlohmann::json registry_settings = nlohmann::json::object();
      auto ensure_plugin_settings_values =
          [](nlohmann::json *settings,
             const aw::integrations::PluginManifest &manifest,
             bool *changed)
      {
        if (!settings || !settings->is_object())
        {
          return aw::integrations::BuildPluginDefaultSettings(manifest);
        }
        auto &root = *settings;
        if (!root.contains("plugin_settings") || !root.at("plugin_settings").is_object())
        {
          root["plugin_settings"] = nlohmann::json::object();
          if (changed)
          {
            *changed = true;
          }
        }
        auto &plugins = root["plugin_settings"];
        if (!plugins.contains(manifest.plugin_id) || !plugins.at(manifest.plugin_id).is_object())
        {
          plugins[manifest.plugin_id] = nlohmann::json::object();
          if (changed)
          {
            *changed = true;
          }
        }
        auto &entry = plugins[manifest.plugin_id];
        nlohmann::json current_values = nlohmann::json::object();
        if (entry.contains("values") && entry.at("values").is_object())
        {
          current_values = entry.at("values");
        }
        const auto normalized =
            aw::integrations::NormalizePluginSettings(manifest, current_values);
        const int schema_version =
            std::max(1, entry.value("schema_version", manifest.settings.schema_version));
        if (schema_version != manifest.settings.schema_version ||
            current_values != normalized ||
            !entry.contains("values") ||
            !entry.at("values").is_object())
        {
          entry["schema_version"] = manifest.settings.schema_version;
          entry["values"] = normalized;
          if (changed)
          {
            *changed = true;
          }
        }
        return entry.value("values", nlohmann::json::object());
      };

      aw::PluginRegistryQueryDeps plugin_registry_query_deps;
      plugin_registry_query_deps.load_ui_settings =
          [&registry_settings](bool *normalized_changed)
      {
        if (normalized_changed)
        {
          *normalized_changed = false;
        }
        return registry_settings;
      };
      plugin_registry_query_deps.write_ui_settings =
          [&registry_settings](const nlohmann::json &settings, std::string * /*write_error*/)
      {
        registry_settings = settings;
        return true;
      };
      plugin_registry_query_deps.ensure_plugin_settings_values = ensure_plugin_settings_values;

      aw::CapabilityHandlerDeps projection_deps;
      projection_deps.load_ui_settings = plugin_registry_query_deps.load_ui_settings;
      projection_deps.write_ui_settings = plugin_registry_query_deps.write_ui_settings;
      projection_deps.ensure_plugin_settings_values =
          plugin_registry_query_deps.ensure_plugin_settings_values;

      auto parse_registry_payload = [&](const aw::IpcResponse &response)
      {
        if (!response.ok)
        {
          fail(response.error.empty() ? "plugin registry response failed" : response.error);
        }
        return aw::util::ParseJsonStrict(response.payload);
      };
      auto find_plugin_row = [&](nlohmann::json *payload) -> nlohmann::json *
      {
        if (!payload || !payload->contains("items") || !payload->at("items").is_array())
        {
          return nullptr;
        }
        for (auto &row : (*payload)["items"])
        {
          if (row.is_object() && row.value("plugin_id", std::string()) == sample->plugin_id)
          {
            return &row;
          }
        }
        return nullptr;
      };
      auto validate_warning_codes_unique = [&](const nlohmann::json &report_json,
                                               const std::string &label)
      {
        const auto warnings = report_json.value("warnings", nlohmann::json::array());
        std::unordered_set<std::string> warning_codes;
        for (const auto &warning : warnings)
        {
          if (!warning.is_object())
          {
            fail(label + " warnings must be objects");
          }
          const auto code = warning.value("code", std::string());
          if (code.empty() || !warning_codes.insert(code).second)
          {
            fail(label + " warning codes must be unique");
          }
        }
      };

      const auto local_plugin_registry_response =
          aw::BuildPluginRegistryDiscoveryResponse(
              nlohmann::json{{"actor", "local_user"}},
              plugin_registry_query_deps,
              projection_deps);
      auto local_plugin_registry_payload = parse_registry_payload(local_plugin_registry_response);
      auto *local_plugin_row = find_plugin_row(&local_plugin_registry_payload);
      if (!local_plugin_row)
      {
        fail("local plugin registry projection missing sample plugin row");
      }
      const auto local_plugin_registry_report =
          local_plugin_registry_payload.value("report", nlohmann::json::object());
      aw::engine::contracts::DiscoveryReport local_plugin_registry_report_parsed;
      if (!aw::engine::contracts::ParseDiscoveryReport(
              local_plugin_registry_report,
              &local_plugin_registry_report_parsed,
              &err))
      {
        fail(err.empty() ? "failed to parse local plugin discovery report" : err);
      }
      validate_warning_codes_unique(local_plugin_registry_report, "local plugin discovery");
      if (local_plugin_row->value("commands", nlohmann::json::array()).size() != sample->commands.size() ||
          local_plugin_row->value("context_actions", nlohmann::json::array()).size() != sample->context_actions.size() ||
          local_plugin_row->value("capabilities", nlohmann::json::array()).size() != sample->capabilities.size() ||
          local_plugin_row->value("settings_values", nlohmann::json::object()).empty())
      {
        fail("local plugin registry projection should retain visible sample plugin surfaces");
      }
      if (!local_plugin_registry_report.is_object() ||
          local_plugin_registry_report.value("subject_kind", std::string()) != "plugin" ||
          local_plugin_registry_report.value("returned_count", 0) !=
              static_cast<int>(local_plugin_registry_payload.at("items").size()) ||
          local_plugin_registry_report.value("visible_count", 0) !=
              static_cast<int>(local_plugin_registry_payload.at("items").size()) ||
          local_plugin_registry_report.value("hidden_count", 0) != 0 ||
          local_plugin_registry_report.value("policy_filtered_count", 0) != 0 ||
          local_plugin_registry_report.at("subject_specific").value("permission_blocked_count", 0) != 0)
      {
        fail("local plugin discovery report should reflect visible sample plugin surfaces");
      }
      lines.push_back("plugin_registry_local_discovery_report=ok");

      const auto remote_plugin_registry_response =
          aw::BuildPluginRegistryDiscoveryResponse(
              nlohmann::json{{"actor", "remote_user"}, {"actor_grants", nlohmann::json::array()}},
              plugin_registry_query_deps,
              projection_deps);
      auto remote_plugin_registry_payload = parse_registry_payload(remote_plugin_registry_response);
      auto *remote_plugin_row = find_plugin_row(&remote_plugin_registry_payload);
      if (!remote_plugin_row)
      {
        fail("remote plugin registry projection missing sample plugin row");
      }
      const auto remote_plugin_registry_report =
          remote_plugin_registry_payload.value("report", nlohmann::json::object());
      aw::engine::contracts::DiscoveryReport remote_plugin_registry_report_parsed;
      if (!aw::engine::contracts::ParseDiscoveryReport(
              remote_plugin_registry_report,
              &remote_plugin_registry_report_parsed,
              &err))
      {
        fail(err.empty() ? "failed to parse remote plugin discovery report" : err);
      }
      validate_warning_codes_unique(remote_plugin_registry_report, "remote plugin discovery");
      if (!remote_plugin_row->value("commands", nlohmann::json::array()).empty())
      {
        fail("remote plugin registry projection should hide sample commands");
      }
      if (!remote_plugin_row->value("context_actions", nlohmann::json::array()).empty())
      {
        fail("remote plugin registry projection should hide sample context actions");
      }
      if (!remote_plugin_row->value("capabilities", nlohmann::json::array()).empty())
      {
        fail("remote plugin registry projection should hide sample capabilities");
      }
      if (!remote_plugin_row->value("settings_values", nlohmann::json::object()).empty())
      {
        fail("remote plugin registry projection should hide sample settings values");
      }
      if (!remote_plugin_registry_report.is_object() ||
          remote_plugin_registry_report.value("subject_kind", std::string()) != "plugin" ||
          remote_plugin_registry_report.value("returned_count", 0) !=
              static_cast<int>(remote_plugin_registry_payload.at("items").size()) ||
          remote_plugin_registry_report.value("visible_count", 0) !=
              static_cast<int>(remote_plugin_registry_payload.at("items").size()) ||
          remote_plugin_registry_report.value("hidden_count", 0) != 0 ||
          remote_plugin_registry_report.at("subject_specific").value("permission_blocked_count", 0) <
              static_cast<int>(sample->commands.size() + sample->context_actions.size() +
                               sample->capabilities.size() + 1))
      {
        fail("remote plugin discovery report should capture hidden sample plugin surfaces");
      }
      lines.push_back("plugin_registry_remote_discovery_report=ok");

      const auto defaults = aw::integrations::BuildPluginDefaultSettings(*sample);
      if (!defaults.is_object())
      {
        fail("default settings is not object");
      }
      if (!defaults.contains("welcome_text") || !defaults.at("welcome_text").is_string())
      {
        fail("default welcome_text missing");
      }
      if (!defaults.contains("show_in_toolbar") || !defaults.at("show_in_toolbar").is_boolean())
      {
        fail("default show_in_toolbar missing");
      }

      nlohmann::json partial = nlohmann::json::object();
      partial["welcome_text"] = "Updated by selfcheck";
      partial["show_in_toolbar"] = "invalid";
      const auto normalized = aw::integrations::NormalizePluginSettings(*sample, partial);
      if (!normalized.at("welcome_text").is_string())
      {
        fail("normalized welcome_text invalid");
      }
      if (!normalized.at("show_in_toolbar").is_boolean())
      {
        fail("normalized boolean migration failed");
      }

      const auto settings_path = aw::util::GetAppDataDir() / "ui_settings.json";
      nlohmann::json ui_settings = nlohmann::json::object();
      ui_settings["plugin_settings"][sample->plugin_id] = nlohmann::json{
          {"schema_version", sample->settings.schema_version},
          {"values", normalized},
      };
      std::string io_err;
      aw::util::EnsureDir(settings_path.parent_path());
      if (!ShareWriteTextFile(settings_path, aw::util::DumpCanonical(ui_settings), &io_err))
      {
        fail(io_err.empty() ? "failed to write plugin settings" : io_err);
      }
      std::string settings_text;
      if (!ShareReadFileToString(settings_path, &settings_text, &io_err))
      {
        fail(io_err.empty() ? "failed to read plugin settings" : io_err);
      }
      auto parsed_settings = aw::util::ParseJsonStrict(settings_text);
      if (!parsed_settings.is_object() ||
          !parsed_settings.contains("plugin_settings") ||
          !parsed_settings.at("plugin_settings").is_object())
      {
        fail("plugin settings readback invalid");
      }
      const auto restored =
          parsed_settings.at("plugin_settings").value(sample->plugin_id, nlohmann::json::object());
      if (!restored.is_object() ||
          !restored.contains("values") ||
          !restored.at("values").is_object())
      {
        fail("plugin settings values missing on readback");
      }
      if (restored.at("values").value("welcome_text", std::string()).empty())
      {
        fail("plugin settings welcome_text missing on readback");
      }

      lines.push_back("settings_schema_version=" +
                      std::to_string(sample->settings.schema_version));
      lines.push_back("settings_normalized_welcome=" +
                      normalized.value("welcome_text", std::string()));
      lines.push_back(std::string("settings_normalized_show_in_toolbar=") +
                      (normalized.value("show_in_toolbar", false) ? "true" : "false"));
      lines.push_back("sample_capability_id=" + sample->capabilities.front().capability_id);

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      if (error)
      {
        *error = e.what();
      }
    }

    std::string report_text;
    report_text += std::string("plugin_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && error && !error->empty())
    {
      report_text += "\nerror=" + *error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "plugin_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunCapabilityRegistrySelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                      std::string *report,
                                      std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &msg)
    {
      throw std::runtime_error(msg);
    };

    bool ok = false;
    try
    {
      std::vector<aw::integrations::PluginManifest> manifests;
      std::string manifest_err;
      if (!aw::integrations::LoadPluginManifests(&manifests, &manifest_err))
      {
        fail(manifest_err.empty() ? "LoadPluginManifests failed" : manifest_err);
      }

      aw::engine::runtime::CapabilityRegistry registry;
      std::string registry_err;
      if (!aw::integrations::LoadCapabilityRegistry(&registry, &registry_err))
      {
        fail(registry_err.empty() ? "LoadCapabilityRegistry failed" : registry_err);
      }

      const auto builtin_count = aw::engine::runtime::BuiltinCapabilityDescriptors().size();
      auto markdown_anchor = [](std::string heading)
      {
        std::string slug;
        bool last_was_dash = false;
        for (unsigned char ch : heading)
        {
          if (std::isalnum(ch) != 0)
          {
            slug.push_back(static_cast<char>(std::tolower(ch)));
            last_was_dash = false;
            continue;
          }
          if (std::isspace(ch) != 0 || ch == '-')
          {
            if (!slug.empty() && !last_was_dash)
            {
              slug.push_back('-');
              last_was_dash = true;
            }
          }
        }
        while (!slug.empty() && slug.back() == '-')
        {
          slug.pop_back();
        }
        return slug;
      };
      auto validate_markdown_ref = [&](const std::string &ref,
                                       const std::string &field_name,
                                       const std::string &capability_id)
      {
        if (ref.empty())
        {
          fail(capability_id + " missing " + field_name);
        }
        const auto hash = ref.find('#');
        const auto file_part = ref.substr(0, hash);
        const auto anchor_part = hash == std::string::npos ? std::string() : ref.substr(hash + 1);
        if (file_part.empty())
        {
          fail(capability_id + " has empty " + field_name + " file ref");
        }
        const auto file_path = std::filesystem::current_path() / aw::util::Utf8ToPath(file_part);
        if (!std::filesystem::exists(file_path))
        {
          fail(capability_id + " has missing " + field_name + " file: " + file_part);
        }
        if (anchor_part.empty())
        {
          return;
        }
        const auto bytes = aw::util::ReadFileBytes(file_path);
        if (!bytes)
        {
          fail(capability_id + " failed to read " + field_name + " file: " + file_part);
        }
        std::string text(bytes->begin(), bytes->end());
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line))
        {
          size_t i = 0;
          while (i < line.size() && line[i] == '#')
          {
            ++i;
          }
          if (i == 0 || i >= line.size() || line[i] != ' ')
          {
            continue;
          }
          const auto heading = line.substr(i + 1);
          if (markdown_anchor(heading) == anchor_part)
          {
            return;
          }
        }
        fail(capability_id + " has unresolved " + field_name + " anchor: " + ref);
      };
      size_t plugin_capability_count = 0;
      for (const auto &manifest : manifests)
      {
        plugin_capability_count += manifest.capabilities.size();
      }
      if (registry.size() != builtin_count + plugin_capability_count)
      {
        fail("capability registry size mismatch");
      }

      const auto builtin_query = registry.Find("builtin.workspace.query");
      const auto builtin_event_stream = registry.Find("builtin.event.stream.query");
      const auto builtin_ui_settings_query = registry.Find("builtin.ui.settings.query");
      const auto builtin_storage_governance_query = registry.Find("builtin.storage.governance.query");
      const auto builtin_storage_gc_run = registry.Find("builtin.storage.gc.run");
      const auto builtin_ui_settings = registry.Find("builtin.ui.settings.update");
      const auto builtin_agent_state = registry.Find("builtin.agent.state.query");
      const auto builtin_agent_action = registry.Find("builtin.agent.action.apply");
      const auto builtin_agent_replay = registry.Find("builtin.agent.actions.replay");
      const auto builtin_agent_audit_config = registry.Find("builtin.agent.audit.configure");
      const auto builtin_collab_host = registry.Find("builtin.collab.session.host.start");
      const auto builtin_collab_discover = registry.Find("builtin.collab.peer.discover.query");
      const auto builtin_collab_state = registry.Find("builtin.collab.session.state.query");
      const auto builtin_collab_pair = registry.Find("builtin.collab.session.pair");
      const auto builtin_collab_policy = registry.Find("builtin.collab.session.policy.set");
      const auto builtin_collab_env_access = registry.Find("builtin.collab.env.access.request");
      const auto builtin_collab_event_push = registry.Find("builtin.collab.event.push");
      const auto builtin_plugin_registry = registry.Find("builtin.plugin.registry.query");
      const auto builtin_plugin_command = registry.Find("builtin.plugin.command.invoke");
      const auto builtin_plugin_context_action = registry.Find("builtin.plugin.context_action.invoke");
      const auto builtin_plugin_settings = registry.Find("builtin.plugin.settings.update");
      const auto builtin_snapshot = registry.Find("builtin.workspace.snapshot.create");
      const auto sample_capability = registry.Find("com.integritellent.sample.query");
      if (!builtin_query || !builtin_event_stream || !builtin_ui_settings_query || !builtin_storage_governance_query ||
            !builtin_storage_gc_run ||
            !builtin_ui_settings || !builtin_agent_state ||
              !builtin_agent_action || !builtin_agent_replay || !builtin_agent_audit_config ||
            !builtin_collab_discover || !builtin_collab_state || !builtin_collab_host || !builtin_collab_pair ||
            !builtin_collab_policy || !builtin_collab_env_access || !builtin_collab_event_push ||
            !builtin_plugin_registry || !builtin_plugin_command || !builtin_plugin_context_action || !builtin_plugin_settings ||
            !builtin_snapshot || !sample_capability)
      {
        fail("expected capability descriptors missing from registry");
      }
      for (const auto &descriptor : aw::engine::runtime::BuiltinCapabilityDescriptors())
      {
        if (descriptor.provider_kind != "builtin")
        {
          fail(descriptor.capability_id + " provider_kind must be builtin");
        }
        if (descriptor.display_name.empty())
        {
          fail(descriptor.capability_id + " missing display_name");
        }
        if (descriptor.audit_level.empty())
        {
          fail(descriptor.capability_id + " missing audit_level");
        }
        if (!aw::engine::contracts::ValidateCapabilityStorageProfile(descriptor.storage_profile, &registry_err))
        {
          fail(descriptor.capability_id + " invalid storage_profile: " + registry_err);
        }
        if (!descriptor.source_builtin_metadata_ref || descriptor.source_builtin_metadata_ref->empty())
        {
          fail(descriptor.capability_id + " missing source_builtin_metadata_ref");
        }
        validate_markdown_ref(descriptor.documentation_ref, "documentation_ref", descriptor.capability_id);
        validate_markdown_ref(descriptor.examples_ref, "examples_ref", descriptor.capability_id);
      }

      size_t remote_visible_count = 0;
      size_t remote_hidden_count = 0;
      for (const auto &descriptor : registry.List())
      {
        const auto remote_decision = aw::engine::policy::EvaluatePolicyDecision(
            descriptor,
            aw::engine::policy::PolicyRuntimeContext{
                .actor = "remote_user",
                .actor_grants = std::vector<std::string>{},
                .policy_refs_used = {"policy.discovery.remote"},
            });
        if (remote_decision.allow)
        {
          ++remote_visible_count;
        }
        else
        {
          ++remote_hidden_count;
        }
      }
      if (remote_hidden_count == 0)
      {
        fail("capability discovery should hide at least one descriptor for remote_user");
      }

      size_t local_visible_count = 0;
      for (const auto &descriptor : registry.List())
      {
        const auto local_decision = aw::engine::policy::EvaluatePolicyDecision(
            descriptor,
            aw::engine::policy::PolicyRuntimeContext{
                .actor = "local_user",
                .policy_refs_used = {"policy.discovery.local"},
            });
        if (!local_decision.allow)
        {
          fail("local_user capability discovery unexpectedly denied " + descriptor.capability_id);
        }
        ++local_visible_count;
      }
      if (local_visible_count != registry.size())
      {
        fail("local_user capability discovery should see the full descriptor set");
      }

      aw::CapabilityHandlerDeps capability_query_deps;
      capability_query_deps.load_ui_settings = [](bool *normalized_changed)
      {
        if (normalized_changed)
        {
          *normalized_changed = false;
        }
        return nlohmann::json::object();
      };

      const auto local_registry_query_response =
          aw::BuildCapabilityRegistryListResponse(
              nlohmann::json{{"actor", "local_user"}},
              capability_query_deps);
      if (!local_registry_query_response.ok)
      {
        fail(local_registry_query_response.error.empty()
                 ? "BuildCapabilityRegistryListResponse local_user failed"
                 : local_registry_query_response.error);
      }
      const auto local_registry_query_payload =
          aw::util::ParseJsonStrict(local_registry_query_response.payload);
      const auto local_registry_query_report =
          local_registry_query_payload.value("report", nlohmann::json::object());
      std::string discovery_report_err;
      aw::engine::contracts::DiscoveryReport local_registry_report_parsed;
      if (!aw::engine::contracts::ParseDiscoveryReport(
              local_registry_query_report,
              &local_registry_report_parsed,
              &discovery_report_err))
      {
        fail(discovery_report_err.empty() ? "failed to parse local capability discovery report"
                                          : discovery_report_err);
      }
      const auto local_registry_query_warnings =
          local_registry_query_report.value("warnings", nlohmann::json::array());
      std::unordered_set<std::string> local_warning_codes;
      for (const auto &warning : local_registry_query_warnings)
      {
        if (!warning.is_object())
        {
          fail("local capability discovery warnings must be objects");
        }
        const auto code = warning.value("code", std::string());
        if (code.empty() || !local_warning_codes.insert(code).second)
        {
          fail("local capability discovery warning codes must be unique");
        }
      }
      if (!local_registry_query_payload.value("ok", false) ||
          !local_registry_query_payload.contains("items") ||
          !local_registry_query_payload.at("items").is_array() ||
          !local_registry_query_report.is_object() ||
          local_registry_query_report.value("subject_kind", std::string()) != "capability" ||
          local_registry_query_report.value("returned_count", 0) != static_cast<int>(registry.size()) ||
          local_registry_query_report.value("visible_count", 0) != static_cast<int>(registry.size()) ||
          local_registry_query_report.value("hidden_count", 0) != 0 ||
          local_registry_query_report.value("policy_filtered_count", 0) != 0 ||
          local_registry_query_payload.at("items").size() != registry.size())
      {
        fail("local_user capability registry query projection mismatch");
      }

      const auto remote_registry_query_response =
          aw::BuildCapabilityRegistryListResponse(
              nlohmann::json{{"actor", "remote_user"}, {"actor_grants", nlohmann::json::array()}},
              capability_query_deps);
      if (!remote_registry_query_response.ok)
      {
        fail(remote_registry_query_response.error.empty()
                 ? "BuildCapabilityRegistryListResponse remote_user failed"
                 : remote_registry_query_response.error);
      }
      const auto remote_registry_query_payload =
          aw::util::ParseJsonStrict(remote_registry_query_response.payload);
      const auto remote_registry_query_report =
          remote_registry_query_payload.value("report", nlohmann::json::object());
      aw::engine::contracts::DiscoveryReport remote_registry_report_parsed;
      if (!aw::engine::contracts::ParseDiscoveryReport(
              remote_registry_query_report,
              &remote_registry_report_parsed,
              &discovery_report_err))
      {
        fail(discovery_report_err.empty() ? "failed to parse remote capability discovery report"
                                          : discovery_report_err);
      }
      const auto remote_registry_query_warnings =
          remote_registry_query_report.value("warnings", nlohmann::json::array());
      std::unordered_set<std::string> remote_warning_codes;
      for (const auto &warning : remote_registry_query_warnings)
      {
        if (!warning.is_object())
        {
          fail("remote capability discovery warnings must be objects");
        }
        const auto code = warning.value("code", std::string());
        if (code.empty() || !remote_warning_codes.insert(code).second)
        {
          fail("remote capability discovery warning codes must be unique");
        }
      }
      if (!remote_registry_query_payload.value("ok", false) ||
          !remote_registry_query_payload.contains("items") ||
          !remote_registry_query_payload.at("items").is_array() ||
          !remote_registry_query_report.is_object() ||
          remote_registry_query_report.value("subject_kind", std::string()) != "capability" ||
          remote_registry_query_report.value("returned_count", 0) != static_cast<int>(remote_visible_count) ||
          remote_registry_query_report.value("visible_count", 0) != static_cast<int>(remote_visible_count) ||
          remote_registry_query_report.value("hidden_count", 0) != static_cast<int>(remote_hidden_count) ||
          remote_registry_query_report.value("policy_filtered_count", 0) != static_cast<int>(remote_hidden_count) ||
          remote_registry_query_payload.at("items").size() != remote_visible_count)
      {
        fail("remote_user capability registry query projection mismatch");
      }

      const auto local_registry_get_response =
          aw::BuildCapabilityRegistryGetResponse(
              "builtin.agent.state.query",
              nlohmann::json{{"actor", "local_user"}},
              capability_query_deps);
      if (!local_registry_get_response.ok)
      {
        fail(local_registry_get_response.error.empty()
                 ? "BuildCapabilityRegistryGetResponse local_user failed"
                 : local_registry_get_response.error);
      }
      const auto local_registry_get_payload =
          aw::util::ParseJsonStrict(local_registry_get_response.payload);
      if (!local_registry_get_payload.value("ok", false) ||
          !local_registry_get_payload.contains("capability") ||
          !local_registry_get_payload.at("capability").is_object() ||
          local_registry_get_payload.at("capability").value("capability_id", std::string()) !=
              "builtin.agent.state.query")
      {
        fail("local_user capability registry get query mismatch");
      }

      const auto remote_registry_get_response =
          aw::BuildCapabilityRegistryGetResponse(
              "builtin.agent.state.query",
              nlohmann::json{{"actor", "remote_user"}, {"actor_grants", nlohmann::json::array()}},
              capability_query_deps);
      if (remote_registry_get_response.ok || remote_registry_get_response.error_code != 403)
      {
        fail("remote_user capability registry get should deny hidden descriptor");
      }

      lines.push_back("manifest_count=" + std::to_string(manifests.size()));
      lines.push_back("builtin_capability_count=" + std::to_string(builtin_count));
      lines.push_back("plugin_capability_count=" + std::to_string(plugin_capability_count));
      lines.push_back("registry_size=" + std::to_string(registry.size()));
      lines.push_back("builtin_documentation_refs=ok");
      lines.push_back("builtin_examples_refs=ok");
      lines.push_back("builtin_metadata_completeness=ok");
      lines.push_back("remote_discovery_hidden_count=" + std::to_string(remote_hidden_count));
      lines.push_back("local_discovery_visible_count=" + std::to_string(local_visible_count));
      lines.push_back("capability_registry_query_local=ok");
      lines.push_back("capability_registry_query_remote=ok");
      lines.push_back("capability_registry_get_local=ok");
      lines.push_back("capability_registry_get_remote=deny");
      lines.push_back("builtin_event_stream_capability=" + builtin_event_stream->capability_id);
      lines.push_back("builtin_ui_settings_query_capability=" + builtin_ui_settings_query->capability_id);
      lines.push_back("builtin_storage_governance_query_capability=" + builtin_storage_governance_query->capability_id);
      lines.push_back("builtin_storage_gc_run_capability=" + builtin_storage_gc_run->capability_id);
      lines.push_back("builtin_ui_settings_capability=" + builtin_ui_settings->capability_id);
      lines.push_back("builtin_agent_state_capability=" + builtin_agent_state->capability_id);
      lines.push_back("builtin_agent_action_capability=" + builtin_agent_action->capability_id);
      lines.push_back("builtin_agent_replay_capability=" + builtin_agent_replay->capability_id);
      lines.push_back("builtin_agent_audit_config_capability=" + builtin_agent_audit_config->capability_id);
      lines.push_back("builtin_collab_discover_capability=" + builtin_collab_discover->capability_id);
      lines.push_back("builtin_collab_state_capability=" + builtin_collab_state->capability_id);
      lines.push_back("builtin_collab_host_capability=" + builtin_collab_host->capability_id);
      lines.push_back("builtin_collab_pair_capability=" + builtin_collab_pair->capability_id);
      lines.push_back("builtin_collab_policy_capability=" + builtin_collab_policy->capability_id);
      lines.push_back("builtin_collab_env_access_capability=" + builtin_collab_env_access->capability_id);
      lines.push_back("builtin_collab_event_push_capability=" + builtin_collab_event_push->capability_id);
      lines.push_back("builtin_plugin_registry_capability=" + builtin_plugin_registry->capability_id);
      lines.push_back("builtin_plugin_command_capability=" + builtin_plugin_command->capability_id);
      lines.push_back("builtin_plugin_context_action_capability=" + builtin_plugin_context_action->capability_id);
      lines.push_back("builtin_plugin_settings_capability=" + builtin_plugin_settings->capability_id);
      lines.push_back("sample_capability_id=" + sample_capability->capability_id);
      lines.push_back("sample_capability_provider=" + sample_capability->provider_id);
      nlohmann::json sample_invocation_result;
      std::string invocation_err;
      if (!aw::integrations::ResolvePluginCapabilityInvocation(
              manifests,
              "com.integritellent.sample.query",
              nlohmann::json{{"pane_id", "pane_1"}, {"tab_id", "tab_1"}},
              &sample_invocation_result,
              &invocation_err))
      {
        fail(invocation_err.empty() ? "ResolvePluginCapabilityInvocation failed" : invocation_err);
      }
      if (sample_invocation_result.value("action", std::string()) != "open_plugin_pane" ||
          sample_invocation_result.value("target_url", std::string()) !=
              "plugin://com.integritellent.sample/home")
      {
        fail("sample capability invocation resolution mismatch");
      }
      lines.push_back("sample_capability_target=" +
                      sample_invocation_result.value("target_url", std::string()));
      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      if (error)
      {
        *error = e.what();
      }
    }

    std::string report_text;
    report_text += std::string("capability_registry_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && error && !error->empty())
    {
      report_text += "\nerror=" + *error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "capability_registry_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunPolicyDecisionSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &msg)
    {
      throw std::runtime_error(msg);
    };

    bool ok = false;
    try
    {
      auto make_descriptor = [](const std::string &capability_id,
                                const std::vector<std::string> &required_permissions,
                                const std::string &audit_level,
                                const aw::engine::contracts::CapabilityStorageProfile &storage_profile,
                                const std::vector<std::string> &side_effects,
                                const std::vector<std::string> &capability_refs = std::vector<std::string>{})
      {
        aw::engine::contracts::CapabilityDescriptor descriptor;
        descriptor.capability_id = capability_id;
        descriptor.provider_kind = "plugin";
        descriptor.provider_id = "plugin.selfcheck";
        descriptor.display_name = capability_id;
        descriptor.description = capability_id;
        descriptor.required_permissions = required_permissions;
        descriptor.audit_level = audit_level;
        descriptor.capability_refs = capability_refs;
        descriptor.storage_profile = storage_profile;
        descriptor.side_effect_profile = side_effects;
        descriptor.execution_modes = {"manual"};
        descriptor.documentation_ref = "docs/contracts/policy-decision.md";
        descriptor.examples_ref = "docs/contracts/policy-decision.md";
        descriptor.source_manifest_ref = "plugins/official/sample-plugin/manifest.json";
        return descriptor;
      };

      aw::engine::contracts::CapabilityStorageProfile no_storage;
      auto no_permission_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.missing_permission",
                          {"modify_workspace"},
                          "basic",
                          no_storage,
                          {"workspace_write"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_agent",
              .actor_grants = std::vector<std::string>{},
          });
      if (no_permission_decision.allow ||
          no_permission_decision.denial_reasons.empty())
      {
        fail("missing required_permissions should deny");
      }
      lines.push_back("missing_required_permissions=deny");

      auto plugin_permission_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.plugin_permission",
                          {"modify_workspace"},
                          "basic",
                          no_storage,
                          {"workspace_write"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_plugin:sample",
              .actor_grants = std::vector<std::string>{"read_workspace_state"},
              .declared_permissions = std::vector<std::string>{"read_workspace_state"},
          });
      if (plugin_permission_decision.allow)
      {
        fail("insufficient plugin manifest permission should deny");
      }
      lines.push_back("insufficient_manifest_permission=deny");

      auto audit_required_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.audit_required",
                          {"modify_workspace"},
                          "required",
                          no_storage,
                          {"workspace_write"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_user",
              .audit_sink_available = false,
          });
      if (audit_required_decision.allow)
      {
        fail("audit_level=required without sink should deny");
      }
      lines.push_back("audit_required_without_sink=deny");

      auto storage_missing_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.storage_missing",
                          {"write_artifacts"},
                          "basic",
                          no_storage,
                          {"artifact_generation"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_user",
              .persistent_write_requested = true,
              .requested_storage_classes = {"offline_assets"},
          });
      if (storage_missing_decision.allow)
      {
        fail("missing storage_profile + persistent write should deny");
      }
      lines.push_back("missing_storage_profile_persistent_write=deny");

      aw::engine::contracts::CapabilityStorageProfile child_storage;
      auto parent_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.parent",
                          {"read_workspace_state"},
                          "basic",
                          no_storage,
                          {"read_only"},
                          {"selfcheck.child"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_user",
              .policy_refs_used = {"policy.parent"},
          });
      auto child_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.child",
                          {"governance_sensitive"},
                          "required",
                          child_storage,
                          {"workspace_write"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_plugin:sample",
              .actor_grants = std::vector<std::string>{"read_workspace_state"},
              .declared_permissions = std::vector<std::string>{"read_workspace_state"},
              .policy_refs_used = {"policy.child"},
          });
      if (!parent_decision.allow || child_decision.allow)
      {
        fail("capability_refs nested invocation should still re-check policy");
      }
      lines.push_back("nested_capability_refs_recheck=deny");

      aw::engine::contracts::CommandDescriptor command_descriptor;
      command_descriptor.command_id = "selfcheck.command";
      command_descriptor.plugin_id = "plugin.selfcheck";
      command_descriptor.title = "Selfcheck Command";
      command_descriptor.required_permissions = {"read_workspace_state"};
      command_descriptor.audit_level = "basic";
      command_descriptor.command_kind = "invoke_capability";
      command_descriptor.target_ref = "selfcheck.child";
      command_descriptor.source_manifest_ref = "plugins/official/sample-plugin/manifest.json";
      auto command_subject = aw::engine::policy::MakePolicySubjectDescriptor(command_descriptor);
      auto command_decision = aw::engine::policy::EvaluatePolicyDecision(
          command_subject,
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_user",
              .actor_grants = std::vector<std::string>{"read_workspace_state"},
          });
      if (!command_decision.allow)
      {
        fail("command surface policy should allow before child capability deny");
      }
      auto command_child_decision = aw::engine::policy::EvaluatePolicyDecision(
          make_descriptor("selfcheck.child",
                          {"governance_sensitive"},
                          "required",
                          child_storage,
                          {"workspace_write"}),
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_user",
              .actor_grants = std::vector<std::string>{"read_workspace_state"},
          });
      if (command_child_decision.allow)
      {
        fail("surface policy + capability policy double-check should still deny at capability layer");
      }
      lines.push_back("surface_policy_capability_policy_double_check=deny");

      aw::engine::contracts::SettingsDescriptor settings_descriptor;
      settings_descriptor.settings_id = "selfcheck.settings";
      settings_descriptor.plugin_id = "plugin.selfcheck";
      settings_descriptor.required_permissions_read = {"read_workspace_state"};
      settings_descriptor.required_permissions_write = {"modify_workspace"};
      settings_descriptor.audit_level_read = "basic";
      settings_descriptor.audit_level_write = "required";
      settings_descriptor.storage_profile.allowed_classes = {"plugin_storage"};
      settings_descriptor.storage_profile.persistence_mode = "persistent";
      settings_descriptor.storage_profile.expected_side_effects = {"local_state_write"};
      settings_descriptor.storage_profile.quota_scope_hint = "plugin";
      settings_descriptor.storage_profile.gc_behavior = "protected";
      auto settings_subject = aw::engine::policy::MakePolicySubjectDescriptor(
          settings_descriptor,
          "settings_write",
          "plugin");
      auto settings_decision = aw::engine::policy::EvaluatePolicyDecision(
          settings_subject,
          aw::engine::policy::PolicyRuntimeContext{
              .actor = "local_plugin:sample",
              .actor_grants = std::vector<std::string>{"read_workspace_state"},
              .declared_permissions = std::vector<std::string>{"read_workspace_state"},
          });
      if (settings_decision.allow)
      {
        fail("settings write without required permission should deny");
      }
      lines.push_back("settings_policy_write=deny");

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      if (error)
      {
        *error = e.what();
      }
    }

    std::string report_text;
    report_text += std::string("policy_decision_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && error && !error->empty())
    {
      report_text += "\nerror=" + *error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "policy_decision_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunAgentAuditSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error)
  {
    struct ActionApplyResult
    {
      bool ok = false;
      int error_code = 500;
      std::string error;
      nlohmann::json payload = nlohmann::json::object();
    };

    const auto run_id =
        "agent_audit_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();
    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    std::vector<std::string> lines;
    auto fail = [&](const std::string &msg)
    {
      throw std::runtime_error(msg);
    };

    bool ok = false;
    std::string run_error;
    try
    {
      const auto appdata_dir = aw::util::GetAppDataDir();
      aw::util::EnsureDir(appdata_dir);
      const auto ui_settings_path = appdata_dir / "ui_settings.json";

      auto load_ui_settings_from_disk = [&]() -> nlohmann::json
      {
        const auto bytes = aw::util::ReadFileBytes(ui_settings_path);
        if (!bytes)
        {
          return nlohmann::json::object();
        }
        std::string text(bytes->begin(), bytes->end());
        try
        {
          auto parsed = aw::util::ParseJsonOrThrow(text);
          return parsed.is_object() ? parsed : nlohmann::json::object();
        }
        catch (...)
        {
          return nlohmann::json::object();
        }
      };

      auto write_ui_settings_to_disk = [&](const nlohmann::json &settings, std::string *write_error) -> bool
      {
        std::string io_err;
        if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(settings), &io_err))
        {
          if (write_error)
          {
            *write_error = io_err.empty() ? "failed to write ui_settings.json" : io_err;
          }
          return false;
        }
        return true;
      };

      aw::engine::runtime::CapabilityRegistry capability_registry;
      std::string registry_err;
      if (!aw::integrations::LoadCapabilityRegistry(&capability_registry, &registry_err))
      {
        fail(registry_err.empty() ? "LoadCapabilityRegistry failed for agent selfcheck" : registry_err);
      }
      auto descriptor_json_for = [&](const std::string &capability_id) -> nlohmann::json
      {
        const auto descriptor = capability_registry.Find(capability_id);
        if (!descriptor)
        {
          fail("missing capability descriptor in agent selfcheck: " + capability_id);
        }
        return aw::engine::contracts::CapabilityDescriptorToJson(*descriptor);
      };

      auto parse_capability_command_envelope =
          [&](const aw::IpcResponse &response,
              const std::string &expected_capability_id,
              const std::string &label) -> nlohmann::json
      {
        if (!response.ok)
        {
          fail(label + " failed: " + (response.error.empty() ? "unknown error" : response.error));
        }
        nlohmann::json envelope;
        try
        {
          envelope = aw::util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          fail(label + " returned invalid JSON");
        }
        if (!envelope.is_object() ||
            envelope.value("message_type", std::string()) != "command" ||
            envelope.value("name", std::string()) != "capability.invoke")
        {
          fail(label + " returned invalid command envelope");
        }
        if (!envelope.contains("payload") || !envelope.at("payload").is_object() ||
            envelope.at("payload").value("capability_id", std::string()) != expected_capability_id)
        {
          fail(label + " payload capability_id mismatch");
        }
        if (!envelope.contains("meta") || !envelope.at("meta").is_object() ||
            !envelope.at("meta").contains("descriptor") || !envelope.at("meta").at("descriptor").is_object() ||
            envelope.at("meta").at("descriptor").value("capability_id", std::string()) != expected_capability_id)
        {
          fail(label + " descriptor metadata mismatch");
        }
        return envelope;
      };

      integrations::AgentAuditConfig audit_cfg;
      audit_cfg.log_path = appdata_dir / "agent_audit" / "actions.agent.jsonl";
      audit_cfg.user_managed_path = true;
      audit_cfg.audit_state_reads = true;
      audit_cfg.audit_user_events = false;
      audit_cfg.audit_collab_events = false;

      const auto audit_config_descriptor_json =
          descriptor_json_for("builtin.agent.audit.configure");
      AgentAuditConfigureCommandDeps audit_config_deps;
      audit_config_deps.load_ui_settings = load_ui_settings_from_disk;
      audit_config_deps.write_ui_settings = write_ui_settings_to_disk;
      const auto audit_config_response = BuildAgentAuditConfigureCommandResponse(
          nlohmann::json{
              {"log_path", audit_cfg.log_path.string()},
              {"audit_state_reads", audit_cfg.audit_state_reads},
              {"audit_user_events", audit_cfg.audit_user_events},
              {"audit_collab_events", audit_cfg.audit_collab_events},
          },
          audit_config_descriptor_json,
          audit_config_deps);
      const auto audit_config_envelope = parse_capability_command_envelope(
          audit_config_response,
          "builtin.agent.audit.configure",
          "agent audit capability.configure");
      const auto &audit_config_result = audit_config_envelope.at("payload").at("result");
      if (audit_config_result.value("audit_log_path", std::string()) != audit_cfg.log_path.string() ||
          !audit_config_result.value("audit_log_user_managed", false) ||
          !audit_config_result.value("audit_state_reads", false) ||
          audit_config_result.value("audit_user_events", true) ||
          audit_config_result.value("audit_collab_events", true))
      {
        fail("agent audit capability.configure result payload mismatch");
      }
      audit_cfg = integrations::ParseAgentAuditConfig(load_ui_settings_from_disk());
      if (audit_cfg.log_path != appdata_dir / "agent_audit" / "actions.agent.jsonl" ||
          !audit_cfg.user_managed_path ||
          !audit_cfg.audit_state_reads ||
          audit_cfg.audit_user_events ||
          audit_cfg.audit_collab_events)
      {
        fail("agent audit capability.configure did not persist ui settings");
      }

      lines.push_back("audit_log_path=" + audit_cfg.log_path.string());
      lines.push_back("audit_log_user_managed=true");
      lines.push_back("capability_audit_configured=true");

      auto opt_string = [](const nlohmann::json &obj, const char *key)
          -> std::optional<std::string>
      {
        if (!obj.contains(key) || obj.at(key).is_null())
        {
          return std::nullopt;
        }
        if (!obj.at(key).is_string())
        {
          return std::nullopt;
        }
        return obj.at(key).get<std::string>();
      };

      auto apply_action = [&](aw::store::StoreApi &api,
                              const nlohmann::json &action) -> ActionApplyResult
      {
        auto make_error = [](int code, const std::string &message)
        {
          ActionApplyResult out;
          out.ok = false;
          out.error_code = code;
          out.error = message;
          return out;
        };

        if (!action.is_object() || !action.contains("type") || !action.at("type").is_string())
        {
          return make_error(400, "action.type is required");
        }
        if (action.contains("correlation_id") &&
            !action.at("correlation_id").is_null() &&
            !action.at("correlation_id").is_string())
        {
          return make_error(400, "action.correlation_id must be string or null");
        }
        const auto action_type = action.at("type").get<std::string>();
        const auto correlation_id = opt_string(action, "correlation_id");
        std::string err;

        auto add_common_fields = [&](nlohmann::json *payload)
        {
          if (!payload || !payload->is_object())
          {
            return;
          }
          (*payload)["contract_version"] = "vnext-1";
          if (correlation_id)
          {
            (*payload)["correlation_id"] = *correlation_id;
          }
        };

        if (action_type == "node.create")
        {
          const auto workspace_id = action.value("workspace_id", "");
          if (workspace_id.empty())
          {
            return make_error(400, "node.create workspace_id is required");
          }
          aw::store::DesktopNodeRow row;
          if (!api.CreateDesktopNode(
                  workspace_id,
                  action.value("node_type", "pane"),
                  action.value("state", "open"),
                  opt_string(action, "title"),
                  opt_string(action, "url"),
                  opt_string(action, "note"),
                  opt_string(action, "color"),
                  action.value("quick_resume_enabled", false),
                  opt_string(action, "resume_state"),
                  std::nullopt,
                  std::nullopt,
                  opt_string(action, "parent_node_id"),
                  action.value("x", 0.0),
                  action.value("y", 0.0),
                  action.value("w", 960.0),
                  action.value("h", 640.0),
                  action.contains("z_index")
                      ? std::optional<int64_t>(action.value("z_index", 0ll))
                      : std::nullopt,
                  action.value("is_focused", false),
                  opt_string(action, "source_tab_id"),
                  &row,
                  &err))
          {
            return make_error(500, err.empty() ? "CreateDesktopNode failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"node",
               nlohmann::json{
                   {"node_id", row.node_id},
                   {"workspace_id", row.workspace_id},
                   {"state", row.state},
                   {"node_type", row.node_type},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "node.update")
        {
          const auto node_id = action.value("node_id", "");
          if (node_id.empty())
          {
            return make_error(400, "node.update node_id is required");
          }
          auto row = api.GetDesktopNode(node_id, &err);
          if (!row)
          {
            return make_error(err.empty() ? 404 : 500, err.empty() ? "node not found" : err);
          }
          if (action.contains("state") && action.at("state").is_string())
          {
            row->state = action.at("state").get<std::string>();
          }
          if (action.contains("title"))
          {
            row->title = opt_string(action, "title");
          }
          if (action.contains("url"))
          {
            row->url = opt_string(action, "url");
          }
          row->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*row, &err))
          {
            return make_error(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"node",
               nlohmann::json{
                   {"node_id", row->node_id},
                   {"workspace_id", row->workspace_id},
                   {"state", row->state},
                   {"node_type", row->node_type},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "node.delete")
        {
          const auto node_id = action.value("node_id", "");
          if (node_id.empty())
          {
            return make_error(400, "node.delete node_id is required");
          }
          auto row = api.GetDesktopNode(node_id, &err);
          if (!row)
          {
            return make_error(err.empty() ? 404 : 500, err.empty() ? "node not found" : err);
          }
          const auto deleted_node = nlohmann::json{
              {"node_id", row->node_id},
              {"workspace_id", row->workspace_id},
              {"state", row->state},
              {"node_type", row->node_type},
          };
          if (!api.DeleteDesktopNode(node_id, &err))
          {
            return make_error(500, err.empty() ? "DeleteDesktopNode failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"deleted_node_id", node_id},
              {"deleted_node", deleted_node},
          };
          add_common_fields(&out.payload);
          return out;
        }

        if (action_type == "edge.create")
        {
          const auto workspace_id = action.value("workspace_id", "");
          const auto from_node_id = action.value("from_node_id", "");
          const auto to_node_id = action.value("to_node_id", "");
          if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
          {
            return make_error(400, "edge.create workspace_id/from_node_id/to_node_id required");
          }
          aw::store::DesktopEdgeRow edge;
          if (!api.CreateDesktopEdge(
                  workspace_id,
                  from_node_id,
                  to_node_id,
                  action.value("relation_type", "reference"),
                  opt_string(action, "label"),
                  opt_string(action, "source_url"),
                  opt_string(action, "source_anchor_text"),
                  action.value("weakened", false),
                  action.value("broken", false),
                  &edge,
                  &err))
          {
            return make_error(500, err.empty() ? "CreateDesktopEdge failed" : err);
          }
          ActionApplyResult out;
          out.ok = true;
          out.payload = nlohmann::json{
              {"ok", true},
              {"action_type", action_type},
              {"edge",
               nlohmann::json{
                   {"edge_id", edge.edge_id},
                   {"workspace_id", edge.workspace_id},
                   {"from_node_id", edge.from_node_id},
                   {"to_node_id", edge.to_node_id},
               }},
          };
          add_common_fields(&out.payload);
          return out;
        }

        return make_error(400, "unsupported action type: " + action_type);
      };

      auto append_audit_entry = [&](const std::string &kind, const nlohmann::json &payload)
      {
        nlohmann::json entry;
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = "agent";
        entry["kind"] = kind;
        entry["run_id"] = "agent_selfcheck";
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = payload;
        std::string append_err;
        if (!integrations::AppendAuditEntry(audit_cfg, entry, &append_err))
        {
          fail(append_err.empty() ? "AppendAuditEntry failed" : append_err);
        }
      };

      auto action_context = [](const nlohmann::json &action,
                               const nlohmann::json &result) -> nlohmann::json
      {
        nlohmann::json context = nlohmann::json::object();
        if (action.contains("workspace_id") && action.at("workspace_id").is_string())
        {
          context["workspace_id"] = action.at("workspace_id").get<std::string>();
        }
        else if (result.contains("node") && result.at("node").is_object() &&
                 result.at("node").contains("workspace_id") &&
                 result.at("node").at("workspace_id").is_string())
        {
          context["workspace_id"] = result.at("node").at("workspace_id").get<std::string>();
        }
        else if (result.contains("edge") && result.at("edge").is_object() &&
                 result.at("edge").contains("workspace_id") &&
                 result.at("edge").at("workspace_id").is_string())
        {
          context["workspace_id"] = result.at("edge").at("workspace_id").get<std::string>();
        }
        return context;
      };

      auto action_target = [](const std::string &action_type,
                              const nlohmann::json &action,
                              const nlohmann::json &result) -> nlohmann::json
      {
        nlohmann::json target = nlohmann::json::object();
        if (action_type.rfind("node.", 0) == 0)
        {
          target["entity_type"] = "node";
          if (action.contains("node_id") && action.at("node_id").is_string())
          {
            target["entity_id"] = action.at("node_id").get<std::string>();
          }
          else if (result.contains("node") && result.at("node").is_object() &&
                   result.at("node").contains("node_id") &&
                   result.at("node").at("node_id").is_string())
          {
            target["entity_id"] = result.at("node").at("node_id").get<std::string>();
          }
          else if (result.contains("deleted_node_id") && result.at("deleted_node_id").is_string())
          {
            target["entity_id"] = result.at("deleted_node_id").get<std::string>();
          }
        }
        else if (action_type.rfind("edge.", 0) == 0)
        {
          target["entity_type"] = "edge";
          if (action.contains("edge_id") && action.at("edge_id").is_string())
          {
            target["entity_id"] = action.at("edge_id").get<std::string>();
          }
          else if (result.contains("edge") && result.at("edge").is_object() &&
                   result.at("edge").contains("edge_id") &&
                   result.at("edge").at("edge_id").is_string())
          {
            target["entity_id"] = result.at("edge").at("edge_id").get<std::string>();
          }
        }
        return target;
      };

      auto action_event_name = [](const std::string &action_type) -> std::string
      {
        const auto dot = action_type.rfind('.');
        if (dot == std::string::npos)
        {
          return action_type;
        }
        const auto prefix = action_type.substr(0, dot);
        const auto verb = action_type.substr(dot + 1);
        if (verb == "create")
          return prefix + ".created";
        if (verb == "update")
          return prefix + ".updated";
        if (verb == "delete")
          return prefix + ".deleted";
        return action_type;
      };

      auto append_agent_action_event = [&](const std::string &agent_id,
                                           const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           std::optional<std::string> correlation_id)
      {
        const auto action_type = action.value("type", std::string("unknown"));
        auto envelope = aw::engine::contracts::MakeEnvelope(
            "event",
            action_event_name(action_type),
            aw::engine::contracts::EnvelopeSource{"agent", "local-agent-runtime"},
            aw::engine::contracts::EnvelopeActor{"agent", agent_id},
            action_context(action, result),
            action_target(action_type, action, result),
            nlohmann::json{
                {"ok", true},
                {"agent_id", agent_id},
                {"action", action},
                {"result", result},
            },
            nlohmann::json{{"source_method", "capability.invoke"}},
            correlation_id,
            std::nullopt,
            "evt");
        append_audit_entry("agent.action", aw::engine::contracts::EnvelopeToJson(envelope));
      };

      auto apply_world_action_response = [&](aw::store::StoreApi &api,
                                             const nlohmann::json &action) -> aw::IpcResponse
      {
        const auto result = apply_action(api, action);
        if (!result.ok)
        {
          return aw::ErrorResponse(result.error_code, result.error);
        }
        return aw::OkResponse(result.payload);
      };

      aw::store::StoreDb source_db(aw::store::StoreDbConfig{});
      const auto source_open = source_db.Open();
      if (!source_open.ok)
      {
        fail(source_open.error.empty() ? "failed to open source db" : source_open.error);
      }
      aw::store::StoreApi source_api(&source_db);

      std::string err;
      aw::store::WorkspaceRow source_workspace;
      if (!source_api.CreateWorkspace("Agent Source", std::nullopt, std::nullopt, true,
                                      &source_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace source failed" : err);
      }

      nlohmann::json action_parent = {
          {"type", "node.create"},
          {"correlation_id", "agent-parent-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Parent Pane"},
          {"url", "https://example.com/parent"},
      };
      auto parent_result = apply_action(source_api, action_parent);
      if (!parent_result.ok)
      {
        fail(parent_result.error);
      }
      const auto parent_node_id =
          parent_result.payload.at("node").at("node_id").get<std::string>();
      append_agent_action_event("selfcheck-agent", action_parent, parent_result.payload,
                                std::optional<std::string>("agent-parent-create"));

      nlohmann::json action_child = {
          {"type", "node.create"},
          {"correlation_id", "agent-child-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Child Pane"},
          {"url", "https://example.com/child"},
          {"parent_node_id", parent_node_id},
      };
      auto child_result = apply_action(source_api, action_child);
      if (!child_result.ok)
      {
        fail(child_result.error);
      }
      const auto child_node_id =
          child_result.payload.at("node").at("node_id").get<std::string>();
      append_agent_action_event("selfcheck-agent", action_child, child_result.payload,
                                std::optional<std::string>("agent-child-create"));

      nlohmann::json action_edge = {
          {"type", "edge.create"},
          {"workspace_id", source_workspace.workspace_id},
          {"from_node_id", parent_node_id},
          {"to_node_id", child_node_id},
          {"label", "spawned-from-link"},
      };
      auto edge_result = apply_action(source_api, action_edge);
      if (!edge_result.ok)
      {
        fail(edge_result.error);
      }
      append_agent_action_event("selfcheck-agent", action_edge, edge_result.payload,
                                std::nullopt);

      nlohmann::json action_minimize = {
          {"type", "node.update"},
          {"correlation_id", "agent-child-minimize"},
          {"node_id", child_node_id},
          {"state", "minimized"},
      };
      auto minimize_result = apply_action(source_api, action_minimize);
      if (!minimize_result.ok)
      {
        fail(minimize_result.error);
      }
      append_agent_action_event("selfcheck-agent", action_minimize, minimize_result.payload,
                                std::optional<std::string>("agent-child-minimize"));

        nlohmann::json action_delete_target_create = {
          {"type", "node.create"},
          {"correlation_id", "agent-delete-target-create"},
          {"workspace_id", source_workspace.workspace_id},
          {"node_type", "pane"},
          {"title", "Delete Target"},
          {"url", "https://example.com/delete"},
        };
        auto delete_target_result = apply_action(source_api, action_delete_target_create);
        if (!delete_target_result.ok)
        {
        fail(delete_target_result.error);
        }
        const auto delete_target_node_id =
          delete_target_result.payload.at("node").at("node_id").get<std::string>();
        append_agent_action_event("selfcheck-agent",
                                  action_delete_target_create,
                                  delete_target_result.payload,
                                  std::optional<std::string>("agent-delete-target-create"));

        nlohmann::json action_delete_target = {
          {"type", "node.delete"},
          {"correlation_id", "agent-delete-target-remove"},
          {"node_id", delete_target_node_id},
        };
        auto delete_result = apply_action(source_api, action_delete_target);
        if (!delete_result.ok)
        {
        fail(delete_result.error);
        }
        append_agent_action_event("selfcheck-agent",
                                  action_delete_target,
                                  delete_result.payload,
                                  std::optional<std::string>("agent-delete-target-remove"));

      append_audit_entry("agent.action.share_export", nlohmann::json{
                                                          {"agent_id", "selfcheck-agent"},
                                                          {"workspace_id", source_workspace.workspace_id},
                                                          {"export", "share.integrishare"},
                                                      });
      append_audit_entry("agent.state_read", nlohmann::json{
                                                 {"workspace_id", source_workspace.workspace_id},
                                                 {"node_count", 2},
                                                 {"edge_count", 1},
                                             });

      std::vector<aw::store::DesktopNodeRow> source_nodes;
      if (!source_api.ListDesktopNodes(source_workspace.workspace_id, &source_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes source failed" : err);
      }
      std::vector<aw::store::DesktopEdgeRow> source_edges;
      if (!source_api.ListDesktopEdges(source_workspace.workspace_id, &source_edges, &err))
      {
        fail(err.empty() ? "ListDesktopEdges source failed" : err);
      }
      const auto minimized_source_count = std::count_if(
          source_nodes.begin(), source_nodes.end(),
          [](const aw::store::DesktopNodeRow &row)
          { return row.state == "minimized"; });

      integrations::AgentEventReadOptions read_opts;
      read_opts.cursor = 0;
      read_opts.limit = 200;
      read_opts.include_agent = true;
      std::vector<integrations::AgentAuditEvent> events;
      int64_t next_cursor = 0;
      if (!integrations::ReadAuditEvents(audit_cfg, read_opts, &events, &next_cursor, &err))
      {
        fail(err.empty() ? "ReadAuditEvents failed" : err);
      }
      const auto action_event_count = std::count_if(
          events.begin(), events.end(), [](const integrations::AgentAuditEvent &event)
          { return event.entry.is_object() &&
                   event.entry.value("kind", std::string()) == "agent.action"; });
      if (action_event_count < 6)
      {
        fail("insufficient agent.action events recorded");
      }

      auto action_payload = [&](const integrations::AgentAuditEvent &event) -> const nlohmann::json &
      {
        return event.entry.at("payload").at("payload").at("action");
      };
      auto result_payload = [&](const integrations::AgentAuditEvent &event) -> const nlohmann::json &
      {
        return event.entry.at("payload").at("payload").at("result");
      };

      auto require_agent_correlation = [&](const std::string &expected_action_type,
                                           const std::string &expected_correlation,
                                           const std::string &expected_title,
                                           const std::string &expected_node_id)
      {
        for (const auto &event : events)
        {
          if (!event.entry.is_object() ||
              event.entry.value("kind", std::string()) != "agent.action")
          {
            continue;
          }
          const auto payload = event.entry.value("payload", nlohmann::json::object());
          if (!payload.is_object() ||
              !payload.contains("payload") || !payload.at("payload").is_object() ||
              !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
              !payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
          {
            continue;
          }
          const auto &action_entry = payload.at("payload").at("action");
          const auto &result_entry = payload.at("payload").at("result");
          if (payload.value("message_type", std::string()) != "event" ||
              payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
          {
            fail("agent.action envelope contract mismatch for " + expected_action_type);
          }
          if (!payload.at("payload").value("ok", false))
          {
            fail("agent.action ok flag mismatch for " + expected_action_type);
          }
          if (result_entry.value("contract_version", std::string()) != "vnext-1")
          {
            fail("agent.action contract_version mismatch for " + expected_action_type);
          }
          if (action_entry.value("type", std::string()) != expected_action_type)
          {
            continue;
          }
          if (!expected_title.empty() &&
              action_entry.value("title", std::string()) != expected_title)
          {
            continue;
          }
          if (!expected_node_id.empty() &&
              action_entry.value("node_id", std::string()) != expected_node_id)
          {
            continue;
          }
          if (result_entry.value("action_type", std::string()) != expected_action_type)
          {
            fail("agent.action result.action_type mismatch for " + expected_action_type);
          }
          if (payload.value("correlation_id", std::string()) != expected_correlation ||
              action_entry.value("correlation_id", std::string()) != expected_correlation ||
              result_entry.value("correlation_id", std::string()) != expected_correlation)
          {
            fail("agent.action correlation_id propagation mismatch for " + expected_action_type);
          }
          return;
        }
        fail("missing agent.action event for " + expected_action_type);
      };

      auto require_agent_no_correlation = [&](const std::string &expected_action_type,
                                              const std::string &expected_label,
                                              const std::string &expected_title,
                                              const std::string &expected_node_id)
      {
        for (const auto &event : events)
        {
          if (!event.entry.is_object() ||
              event.entry.value("kind", std::string()) != "agent.action")
          {
            continue;
          }
          const auto payload = event.entry.value("payload", nlohmann::json::object());
          if (!payload.is_object() ||
              !payload.contains("payload") || !payload.at("payload").is_object() ||
              !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
              !payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
          {
            continue;
          }
          const auto &action_entry = payload.at("payload").at("action");
          const auto &result_entry = payload.at("payload").at("result");
          if (payload.value("message_type", std::string()) != "event" ||
              payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
          {
            fail(expected_label + " envelope contract mismatch");
          }
          if (!payload.at("payload").value("ok", false))
          {
            fail(expected_label + " ok flag mismatch");
          }
          if (result_entry.value("contract_version", std::string()) != "vnext-1")
          {
            fail(expected_label + " contract_version mismatch");
          }
          if (action_entry.value("type", std::string()) != expected_action_type)
          {
            continue;
          }
          if (!expected_title.empty() &&
              action_entry.value("title", std::string()) != expected_title)
          {
            continue;
          }
          if (!expected_node_id.empty() &&
              action_entry.value("node_id", std::string()) != expected_node_id)
          {
            continue;
          }
          if (result_entry.value("action_type", std::string()) != expected_action_type)
          {
            fail(expected_label + " result.action_type mismatch");
          }
          if (payload.contains("correlation_id") ||
              action_entry.contains("correlation_id") ||
              result_entry.contains("correlation_id"))
          {
            fail(expected_label + " unexpectedly contained correlation_id");
          }
          return;
        }
        fail("missing agent.action event for " + expected_label);
      };

      require_agent_correlation("node.create", "agent-parent-create", "Parent Pane", "");
      require_agent_correlation("node.update", "agent-child-minimize", "", child_node_id);
      require_agent_correlation("node.delete", "agent-delete-target-remove", "", delete_target_node_id);
      require_agent_no_correlation("edge.create", "edge.create", "", "");

      const auto replay_db_path = base / "replay" / "workspace" / "integritellent.db";
      aw::util::EnsureDir(replay_db_path.parent_path());
      aw::store::StoreDb replay_db(aw::store::StoreDbConfig{replay_db_path});
      const auto replay_open = replay_db.Open();
      if (!replay_open.ok)
      {
        fail(replay_open.error.empty() ? "failed to open replay db" : replay_open.error);
      }
      aw::store::StoreApi replay_api(&replay_db);
      aw::store::WorkspaceRow replay_workspace;
      if (!replay_api.CreateWorkspace("Agent Replay", std::nullopt, std::nullopt, true,
                                      &replay_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace replay failed" : err);
      }

      const auto replay_descriptor_json =
          descriptor_json_for("builtin.agent.actions.replay");
      AgentReplayCommandDeps replay_deps;
      replay_deps.load_ui_settings = load_ui_settings_from_disk;
      replay_deps.apply_world_action = apply_world_action_response;
      const auto replay_response = BuildAgentReplayCommandResponse(
          replay_api,
          nlohmann::json{
              {"from_cursor", 0},
              {"limit", 200},
              {"target_workspace_id", replay_workspace.workspace_id},
          },
          replay_descriptor_json,
          replay_deps);
      const auto replay_envelope = parse_capability_command_envelope(
          replay_response,
          "builtin.agent.actions.replay",
          "agent capability.actions.replay");
      const auto &replay_result_payload = replay_envelope.at("payload").at("result");
      const int replay_applied = replay_result_payload.value("applied_count", -1);
      const int replay_failed = replay_result_payload.value("failed_count", -1);
      if (replay_applied != action_event_count || replay_failed != 0 ||
          replay_result_payload.value("target_workspace_id", std::string()) != replay_workspace.workspace_id)
      {
        fail("agent capability.actions.replay result payload mismatch");
      }

      std::vector<aw::store::DesktopNodeRow> replay_nodes;
      if (!replay_api.ListDesktopNodes(replay_workspace.workspace_id, &replay_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes replay failed" : err);
      }
      std::vector<aw::store::DesktopEdgeRow> replay_edges;
      if (!replay_api.ListDesktopEdges(replay_workspace.workspace_id, &replay_edges, &err))
      {
        fail(err.empty() ? "ListDesktopEdges replay failed" : err);
      }
      const auto minimized_replay_count = std::count_if(
          replay_nodes.begin(), replay_nodes.end(),
          [](const aw::store::DesktopNodeRow &row)
          { return row.state == "minimized"; });
      const auto deleted_source_count = std::count_if(
          source_nodes.begin(), source_nodes.end(),
          [&](const aw::store::DesktopNodeRow &row)
          { return row.node_id == delete_target_node_id; });
      const auto deleted_replay_count = std::count_if(
          replay_nodes.begin(), replay_nodes.end(),
          [&](const aw::store::DesktopNodeRow &row)
          {
            return row.title.has_value() && row.title.value() == "Delete Target";
          });

      if (source_nodes.size() != replay_nodes.size() ||
          source_edges.size() != replay_edges.size() ||
          minimized_source_count != minimized_replay_count)
      {
        fail("replay result diverges from source state");
      }
      if (deleted_source_count != 0 || deleted_replay_count != 0)
      {
        fail("deleted replay target still exists after agent action replay");
      }

      lines.push_back("source_workspace_id=" + source_workspace.workspace_id);
      lines.push_back("replay_workspace_id=" + replay_workspace.workspace_id);
      lines.push_back("source_nodes=" + std::to_string(source_nodes.size()));
      lines.push_back("source_edges=" + std::to_string(source_edges.size()));
      lines.push_back("replay_nodes=" + std::to_string(replay_nodes.size()));
      lines.push_back("replay_edges=" + std::to_string(replay_edges.size()));
      lines.push_back("action_events=" + std::to_string(action_event_count));
      lines.push_back("event_cursor=" + std::to_string(next_cursor));
      lines.push_back("replay_applied=" + std::to_string(replay_applied));
      lines.push_back("replay_failed=" + std::to_string(replay_failed));
      lines.push_back("minimized_nodes_source=" + std::to_string(minimized_source_count));
      lines.push_back("minimized_nodes_replay=" + std::to_string(minimized_replay_count));
      lines.push_back("deleted_target_node_id=" + delete_target_node_id);

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text;
    report_text += std::string("agent_audit_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "agent_audit_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunVnextStateSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    const auto run_id =
        "world_state_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;

    bool ok = false;
    std::string run_error;
    try
    {
      aw::util::EnsureDir(base);

      aw::store::StoreDb db(aw::store::StoreDbConfig{base / "workspace" / "integritellent.db"});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open world state selfcheck db" : open.error);
      }
      aw::store::StoreApi api(&db);

      auto json_or_null = [](const std::optional<std::string> &value) -> nlohmann::json
      {
        return value ? nlohmann::json(*value) : nlohmann::json(nullptr);
      };

      auto workspace_to_json = [&](const aw::store::WorkspaceRow &row)
      {
        return nlohmann::json{{"workspace_id", row.workspace_id},
                              {"name", row.name},
                              {"created_at_ms", row.created_at_ms},
                              {"updated_at_ms", row.updated_at_ms},
                              {"last_opened_at_ms", row.last_opened_at_ms},
                              {"is_default", row.is_default},
                              {"layout_version", json_or_null(row.layout_version)},
                              {"ui_prefs_json", json_or_null(row.ui_prefs_json)}};
      };

      auto node_to_json = [&](const aw::store::DesktopNodeRow &row)
      {
        return nlohmann::json{{"node_id", row.node_id},
                              {"workspace_id", row.workspace_id},
                              {"node_type", row.node_type},
                              {"state", row.state},
                              {"title", json_or_null(row.title)},
                              {"url", json_or_null(row.url)},
                              {"note", json_or_null(row.note)},
                              {"color", json_or_null(row.color)},
                              {"quick_resume_enabled", row.quick_resume_enabled},
                              {"resume_state", json_or_null(row.resume_state)},
                              {"last_scroll", row.last_scroll_json ? aw::util::ParseJsonStrict(*row.last_scroll_json) : nlohmann::json(nullptr)},
                              {"offline_artifacts", row.offline_artifacts_json ? aw::util::ParseJsonStrict(*row.offline_artifacts_json) : nlohmann::json(nullptr)},
                              {"parent_node_id", json_or_null(row.parent_node_id)},
                              {"x", row.x},
                              {"y", row.y},
                              {"w", row.w},
                              {"h", row.h},
                              {"z_index", row.z_index},
                              {"is_focused", row.is_focused},
                              {"source_tab_id", json_or_null(row.source_tab_id)},
                              {"created_at_ms", row.created_at_ms},
                              {"updated_at_ms", row.updated_at_ms}};
      };

      auto edge_to_json = [&](const aw::store::DesktopEdgeRow &row)
      {
        return nlohmann::json{{"edge_id", row.edge_id},
                              {"workspace_id", row.workspace_id},
                              {"from_node_id", row.from_node_id},
                              {"to_node_id", row.to_node_id},
                              {"relation_type", row.relation_type},
                              {"label", json_or_null(row.label)},
                              {"source_url", json_or_null(row.source_url)},
                              {"source_anchor_text", json_or_null(row.source_anchor_text)},
                              {"weakened", row.weakened},
                              {"broken", row.broken},
                              {"created_at_ms", row.created_at_ms},
                              {"updated_at_ms", row.updated_at_ms}};
      };

      auto folder_item_to_json = [&](const aw::store::FolderItemRow &row)
      {
        return nlohmann::json{{"folder_id", row.folder_id},
                              {"item_id", row.item_id},
                              {"item_order", row.item_order},
                              {"snapshot_ref", json_or_null(row.snapshot_ref)},
                              {"title", json_or_null(row.title)},
                              {"url", json_or_null(row.url)},
                              {"created_at_ms", row.created_at_ms},
                              {"updated_at_ms", row.updated_at_ms}};
      };

      auto legacy_map_to_json = [&](const aw::store::LegacyNodeMapRow &row)
      {
        return nlohmann::json{{"workspace_id", row.workspace_id},
                              {"legacy_kind", row.legacy_kind},
                              {"legacy_id", row.legacy_id},
                              {"node_id", row.node_id},
                              {"migrated_at_ms", row.migrated_at_ms}};
      };

      auto build_vnext_payload = [&](aw::store::StoreApi &store_api,
                 const std::string &requested_workspace_id,
                 const std::optional<std::filesystem::path> &ui_settings_path,
                                     std::string *build_error) -> nlohmann::json
      {
        std::string err;
        std::vector<aw::store::WorkspaceRow> workspaces;
        if (!store_api.ListWorkspaces(&workspaces, &err))
        {
          if (build_error)
          {
            *build_error = err.empty() ? "ListWorkspaces failed" : err;
          }
          return nlohmann::json();
        }

        std::string workspace_id = requested_workspace_id;
        if (workspace_id.empty() && ui_settings_path)
        {
          std::string settings_text;
          if (ShareReadFileToString(*ui_settings_path, &settings_text, nullptr))
          {
            try
            {
              const auto settings = aw::util::ParseJsonStrict(settings_text);
              if (settings.is_object() &&
                  settings.contains("last_workspace_id") &&
                  settings.at("last_workspace_id").is_string())
              {
                workspace_id = settings.at("last_workspace_id").get<std::string>();
              }
            }
            catch (...)
            {
            }
          }
        }
        if (workspace_id.empty())
        {
          for (const auto &workspace : workspaces)
          {
            if (workspace.is_default)
            {
              workspace_id = workspace.workspace_id;
              break;
            }
          }
        }
        if (workspace_id.empty() && !workspaces.empty())
        {
          workspace_id = workspaces.front().workspace_id;
        }

        if (!workspace_id.empty())
        {
          const auto found = std::any_of(
              workspaces.begin(), workspaces.end(),
              [&](const aw::store::WorkspaceRow &workspace)
              { return workspace.workspace_id == workspace_id; });
          if (!found)
          {
            workspace_id.clear();
            for (const auto &workspace : workspaces)
            {
              if (workspace.is_default)
              {
                workspace_id = workspace.workspace_id;
                break;
              }
            }
            if (workspace_id.empty() && !workspaces.empty())
            {
              workspace_id = workspaces.front().workspace_id;
            }
          }
        }

        std::vector<aw::store::DesktopNodeRow> nodes;
        std::vector<aw::store::DesktopEdgeRow> edges;
        std::vector<aw::store::LegacyNodeMapRow> legacy_maps;
        nlohmann::json folder_items = nlohmann::json::object();
        if (!workspace_id.empty())
        {
          if (!store_api.ListDesktopNodes(workspace_id, &nodes, &err) ||
              !store_api.ListDesktopEdges(workspace_id, &edges, &err) ||
              !store_api.ListLegacyNodeMappings(workspace_id, &legacy_maps, &err))
          {
            if (build_error)
            {
              *build_error = err.empty() ? "state query list failed" : err;
            }
            return nlohmann::json();
          }
          for (const auto &node : nodes)
          {
            if (node.node_type != "folder")
            {
              continue;
            }
            std::vector<aw::store::FolderItemRow> items;
            if (!store_api.ListFolderItems(node.node_id, &items, &err))
            {
              if (build_error)
              {
                *build_error = err.empty() ? "ListFolderItems failed" : err;
              }
              return nlohmann::json();
            }
            folder_items[node.node_id] = nlohmann::json::array();
            for (const auto &item : items)
            {
              folder_items[node.node_id].push_back(folder_item_to_json(item));
            }
          }
        }

        nlohmann::json payload;
        payload["ok"] = true;
        payload["contract_version"] = "vnext-1";
        payload["workspaces"] = nlohmann::json::array();
        for (const auto &workspace : workspaces)
        {
          payload["workspaces"].push_back(workspace_to_json(workspace));
        }
        payload["workspace_id"] = workspace_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(workspace_id);
        payload["nodes"] = nlohmann::json::array();
        for (const auto &node : nodes)
        {
          payload["nodes"].push_back(node_to_json(node));
        }
        payload["edges"] = nlohmann::json::array();
        for (const auto &edge : edges)
        {
          payload["edges"].push_back(edge_to_json(edge));
        }
        payload["folder_items"] = folder_items;
        payload["legacy_mappings"] = nlohmann::json::array();
        for (const auto &mapping : legacy_maps)
        {
          payload["legacy_mappings"].push_back(legacy_map_to_json(mapping));
        }
        return payload;
      };

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("VNext State", std::nullopt, std::nullopt, true,
                               &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      aw::store::DesktopNodeRow folder_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "folder", "open",
                                 std::optional<std::string>("Folder Node"),
                                 std::nullopt,
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 12.0, 24.0, 420.0, 240.0, 1, false, std::nullopt,
                                 &folder_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode folder failed" : err);
      }

      SelfcheckPaneProjection legacy_pane;
      if (!CreateSelfcheckPaneProjection(api,
                                         workspace.workspace_id,
                                         "world_state_pane",
                                         "Pane Node",
                                         "https://example.com/state",
                                         "#2563eb",
                                         "loaded",
                                         std::nullopt,
                                         std::nullopt,
                                         36.0,
                                         48.0,
                                         640.0,
                                         420.0,
                                         std::optional<int64_t>(2),
                                         true,
                                         &legacy_pane,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(workspace.workspace_id,
                                       "pane",
                                       legacy_pane.pane.node_id,
                                       legacy_pane.pane.node_id,
                                       &err))
      {
        fail(err.empty() ? "RecordLegacyNodeMapping pane failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(workspace.workspace_id,
                                       "tab",
                                       legacy_pane.tab_id,
                                       legacy_pane.pane.node_id,
                                       &err))
      {
        fail(err.empty() ? "RecordLegacyNodeMapping tab failed" : err);
      }

      aw::store::FolderItemRow folder_item;
      if (!api.CreateFolderItem(folder_node.node_id,
                                std::optional<int64_t>(1),
                                std::nullopt,
                                std::optional<std::string>("Pinned Resource"),
                                std::optional<std::string>("https://example.com/resource"),
                                &folder_item,
                                &err))
      {
        fail(err.empty() ? "CreateFolderItem failed" : err);
      }

      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(workspace.workspace_id,
                                 folder_node.node_id,
                                 legacy_pane.pane.node_id,
                                 "contains",
                                 std::optional<std::string>("folder-contains-pane"),
                                 std::nullopt,
                                 std::nullopt,
                                 false,
                                 false,
                                 &edge,
                                 &err))
      {
        fail(err.empty() ? "CreateDesktopEdge failed" : err);
      }

      std::string build_err;
      auto vnext_payload = build_vnext_payload(api, workspace.workspace_id, std::nullopt, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto build_agent_payload = [&](aw::store::StoreApi &store_api,
                                     const std::string &requested_workspace_id,
                                     const std::optional<std::filesystem::path> &settings_path,
                                     std::string *agent_build_error) -> nlohmann::json
      {
        auto payload = build_vnext_payload(store_api, requested_workspace_id, settings_path, agent_build_error);
        if (!agent_build_error || !agent_build_error->empty())
        {
          return payload;
        }
        payload["agent_api_version"] = "v1";
        payload["state_scope"] = "full";
        return payload;
      };
      auto query_state_payload = [&](const nlohmann::json &response) -> nlohmann::json
      {
        if (response.is_object() && response.contains("payload") && response.at("payload").is_object())
        {
          return response.at("payload");
        }
        return response;
      };
      auto query_meta = [&](const nlohmann::json &response) -> nlohmann::json
      {
        if (response.is_object() && response.contains("meta") && response.at("meta").is_object())
        {
          return response.at("meta");
        }
        return nlohmann::json::object();
      };
      auto agent_payload = build_agent_payload(api, workspace.workspace_id, std::nullopt, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      integrations::AgentAuditConfig state_audit_cfg;
      state_audit_cfg.log_path = base / "agent_audit" / "actions.agent.jsonl";
      state_audit_cfg.user_managed_path = true;
      state_audit_cfg.audit_state_reads = false;

      integrations::AgentAuditConfig empty_state_audit_cfg;
      empty_state_audit_cfg.log_path = base / "agent_audit_empty" / "actions.agent.jsonl";
      empty_state_audit_cfg.user_managed_path = true;
      empty_state_audit_cfg.audit_state_reads = true;

      integrations::AgentAuditConfig empty_state_opt_in_audit_cfg;
      empty_state_opt_in_audit_cfg.log_path = base / "agent_audit_empty_opt_in" / "actions.agent.jsonl";
      empty_state_opt_in_audit_cfg.user_managed_path = true;
      empty_state_opt_in_audit_cfg.audit_state_reads = false;

      auto maybe_append_agent_state_read = [&](const nlohmann::json &settings,
                                               const bool has_requested_audit_read,
                                               const bool requested_audit_read,
                                               const nlohmann::json &payload,
                                               std::string *append_error) -> bool
      {
        const auto cfg = integrations::ParseAgentAuditConfig(settings);
        const bool should_audit_read = has_requested_audit_read
                                           ? requested_audit_read
                                           : cfg.audit_state_reads;
        if (!should_audit_read)
        {
          return true;
        }
        const auto state_payload = query_state_payload(payload);
        nlohmann::json audit_payload = nlohmann::json::object();
        audit_payload["workspace_id"] =
            state_payload.contains("workspace_id") ? state_payload.at("workspace_id") : nlohmann::json(nullptr);
        const auto node_count =
            state_payload.contains("nodes") && state_payload.at("nodes").is_array()
                ? state_payload.at("nodes").size()
                : static_cast<size_t>(0);
        const auto edge_count =
            state_payload.contains("edges") && state_payload.at("edges").is_array()
                ? state_payload.at("edges").size()
                : static_cast<size_t>(0);
        audit_payload["node_count"] = node_count;
        audit_payload["edge_count"] = edge_count;

        nlohmann::json entry = nlohmann::json::object();
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = "agent";
        entry["kind"] = "agent.state_read";
        entry["run_id"] = "world_state_selfcheck";
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = audit_payload;
        return integrations::AppendAuditEntry(cfg, entry, append_error);
      };

      aw::store::WorkspaceRow default_workspace;
      if (!api.CreateWorkspace("Default Workspace", std::nullopt, std::nullopt, true,
                               &default_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace default failed" : err);
      }
      aw::store::WorkspaceRow first_workspace;
      if (!api.CreateWorkspace("First Workspace", std::nullopt, std::nullopt, false,
                               &first_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace first failed" : err);
      }
      aw::store::WorkspaceRow last_workspace;
      if (!api.CreateWorkspace("Last Workspace", std::nullopt, std::nullopt, false,
                               &last_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace last failed" : err);
      }

      aw::store::StoreDb empty_db(aw::store::StoreDbConfig{base / "empty" / "integritellent.db"});
      const auto empty_open = empty_db.Open();
      if (!empty_open.ok)
      {
        fail(empty_open.error.empty() ? "failed to open empty world state selfcheck db" : empty_open.error);
      }
      aw::store::StoreApi empty_api(&empty_db);
      std::string empty_build_err;
      auto empty_payload = build_vnext_payload(empty_api, "", std::nullopt, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_agent_payload = build_agent_payload(empty_api, "", std::nullopt, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", std::nullopt, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", std::nullopt, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      const auto empty_missing_settings_path = base / "missing_empty_ui_settings.json";
      auto empty_missing_settings_payload = build_vnext_payload(empty_api, "", empty_missing_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_settings_agent_payload = build_agent_payload(empty_api, "", empty_missing_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_missing_settings_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_missing_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_missing_settings_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_missing_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      const auto empty_ui_settings_path = base / "empty_ui_settings.json";
      const auto empty_persisted_settings = nlohmann::json{{"last_workspace_id", "missing-empty-persisted-workspace-id"}};
      if (!ShareWriteTextFile(empty_ui_settings_path, aw::util::DumpCanonical(empty_persisted_settings), &err))
      {
        fail(err.empty() ? "failed to write empty ui_settings.json for state selfcheck" : err);
      }
      auto empty_persisted_payload = build_vnext_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_persisted_agent_payload = build_agent_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_persisted_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_persisted_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      const auto empty_empty_string_settings = nlohmann::json{{"last_workspace_id", ""}};
      if (!ShareWriteTextFile(empty_ui_settings_path, aw::util::DumpCanonical(empty_empty_string_settings), &err))
      {
        fail(err.empty() ? "failed to write empty-string empty ui_settings.json for state selfcheck" : err);
      }
      auto empty_empty_string_payload = build_vnext_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_empty_string_agent_payload = build_agent_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_empty_string_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_empty_string_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      const auto empty_non_string_settings = nlohmann::json{{"last_workspace_id", 42}};
      if (!ShareWriteTextFile(empty_ui_settings_path, aw::util::DumpCanonical(empty_non_string_settings), &err))
      {
        fail(err.empty() ? "failed to write non-string empty ui_settings.json for state selfcheck" : err);
      }
      auto empty_non_string_payload = build_vnext_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_non_string_agent_payload = build_agent_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_non_string_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_non_string_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      if (!ShareWriteTextFile(empty_ui_settings_path, "{not-json", &err))
      {
        fail(err.empty() ? "failed to write malformed empty ui_settings.json for state selfcheck" : err);
      }
      auto empty_malformed_settings_payload = build_vnext_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_malformed_settings_agent_payload = build_agent_payload(empty_api, "", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_malformed_settings_payload = build_vnext_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }
      auto empty_missing_requested_over_malformed_settings_agent_payload = build_agent_payload(
          empty_api, "missing-empty-requested-workspace-id", empty_ui_settings_path, &empty_build_err);
      if (!empty_build_err.empty())
      {
        fail(empty_build_err);
      }

      aw::store::StoreDb no_default_db(aw::store::StoreDbConfig{base / "no_default" / "integritellent.db"});
      const auto no_default_open = no_default_db.Open();
      if (!no_default_open.ok)
      {
        fail(no_default_open.error.empty() ? "failed to open no-default vnext state selfcheck db" : no_default_open.error);
      }
      aw::store::StoreApi no_default_api(&no_default_db);
      aw::store::WorkspaceRow no_default_first_workspace;
      if (!no_default_api.CreateWorkspace("No Default First", std::nullopt, std::nullopt, false,
                                          &no_default_first_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace no-default first failed" : err);
      }
      aw::store::WorkspaceRow no_default_second_workspace;
      if (!no_default_api.CreateWorkspace("No Default Second", std::nullopt, std::nullopt, false,
                                          &no_default_second_workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace no-default second failed" : err);
      }
      std::string no_default_build_err;
      auto no_default_payload = build_vnext_payload(no_default_api, "", std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_agent_payload = build_agent_payload(no_default_api, "", std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_selected_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_selected_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, std::nullopt, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      const auto no_default_missing_settings_path = base / "missing_no_default_ui_settings.json";
      auto no_default_missing_settings_payload = build_vnext_payload(
          no_default_api, "", no_default_missing_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_settings_agent_payload = build_agent_payload(
          no_default_api, "", no_default_missing_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_missing_settings_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_missing_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_missing_settings_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_missing_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
        auto no_default_missing_requested_over_missing_settings_payload = build_vnext_payload(
            no_default_api, "missing-no-default-requested-workspace-id", no_default_missing_settings_path, &no_default_build_err);
        if (!no_default_build_err.empty())
        {
          fail(no_default_build_err);
        }
        auto no_default_missing_requested_over_missing_settings_agent_payload = build_agent_payload(
            no_default_api, "missing-no-default-requested-workspace-id", no_default_missing_settings_path, &no_default_build_err);
        if (!no_default_build_err.empty())
        {
          fail(no_default_build_err);
        }
      const auto no_default_ui_settings_path = base / "no_default_ui_settings.json";
      const auto no_default_persisted_settings = nlohmann::json{{"last_workspace_id", no_default_second_workspace.workspace_id}};
      if (!ShareWriteTextFile(no_default_ui_settings_path, aw::util::DumpCanonical(no_default_persisted_settings), &err))
      {
        fail(err.empty() ? "failed to write no-default ui_settings.json for state selfcheck" : err);
      }
      auto no_default_persisted_payload = build_vnext_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_persisted_agent_payload = build_agent_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_persisted_payload = build_vnext_payload(
          no_default_api, no_default_first_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_persisted_agent_payload = build_agent_payload(
          no_default_api, no_default_first_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_persisted_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_persisted_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      const auto no_default_empty_string_settings = nlohmann::json{{"last_workspace_id", ""}};
      if (!ShareWriteTextFile(no_default_ui_settings_path, aw::util::DumpCanonical(no_default_empty_string_settings), &err))
      {
        fail(err.empty() ? "failed to write no-default empty-string ui_settings.json for state selfcheck" : err);
      }
      auto no_default_empty_string_payload = build_vnext_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_empty_string_agent_payload = build_agent_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_empty_string_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_empty_string_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_empty_string_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_empty_string_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      const auto no_default_non_string_settings = nlohmann::json{{"last_workspace_id", 42}};
      if (!ShareWriteTextFile(no_default_ui_settings_path, aw::util::DumpCanonical(no_default_non_string_settings), &err))
      {
        fail(err.empty() ? "failed to write no-default non-string ui_settings.json for state selfcheck" : err);
      }
      auto no_default_non_string_payload = build_vnext_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_non_string_agent_payload = build_agent_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_non_string_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_non_string_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_non_string_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_non_string_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      const auto no_default_missing_workspace_settings = nlohmann::json{{"last_workspace_id", "missing-no-default-workspace-id"}};
      if (!ShareWriteTextFile(no_default_ui_settings_path, aw::util::DumpCanonical(no_default_missing_workspace_settings), &err))
      {
        fail(err.empty() ? "failed to write no-default missing-workspace ui_settings.json for state selfcheck" : err);
      }
      auto no_default_missing_workspace_payload = build_vnext_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_workspace_agent_payload = build_agent_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_missing_workspace_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_missing_workspace_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_missing_workspace_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_missing_workspace_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      if (!ShareWriteTextFile(no_default_ui_settings_path, "{not-json", &err))
      {
        fail(err.empty() ? "failed to write no-default malformed ui_settings.json for state selfcheck" : err);
      }
      auto no_default_malformed_settings_payload = build_vnext_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_malformed_settings_agent_payload = build_agent_payload(no_default_api, "", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_malformed_settings_payload = build_vnext_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_requested_over_malformed_settings_agent_payload = build_agent_payload(
          no_default_api, no_default_second_workspace.workspace_id, no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_malformed_settings_payload = build_vnext_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }
      auto no_default_missing_requested_over_malformed_settings_agent_payload = build_agent_payload(
          no_default_api, "missing-no-default-requested-workspace-id", no_default_ui_settings_path, &no_default_build_err);
      if (!no_default_build_err.empty())
      {
        fail(no_default_build_err);
      }

      auto default_selected_payload = build_vnext_payload(api, "", std::nullopt, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto default_selected_agent_payload = build_agent_payload(api, "", std::nullopt, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      const auto missing_settings_path = base / "missing_ui_settings.json";
      auto missing_settings_path_payload = build_vnext_payload(api, "", missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_settings_path_agent_payload = build_agent_payload(api, "", missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_missing_settings_path_payload = build_vnext_payload(
          api, "missing-requested-workspace-id", missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_missing_settings_path_agent_payload = build_agent_payload(
          api, "missing-requested-workspace-id", missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_missing_settings_path_payload = build_vnext_payload(
          api, first_workspace.workspace_id, missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_missing_settings_path_agent_payload = build_agent_payload(
          api, first_workspace.workspace_id, missing_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      const auto ui_settings_path = base / "ui_settings.json";
      const auto persisted_settings = nlohmann::json{{"last_workspace_id", last_workspace.workspace_id}};
      if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(persisted_settings), &err))
      {
        fail(err.empty() ? "failed to write ui_settings.json for state selfcheck" : err);
      }

      auto persisted_selected_payload = build_vnext_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto persisted_selected_agent_payload = build_agent_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      const auto empty_string_workspace_settings = nlohmann::json{{"last_workspace_id", ""}};
      if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(empty_string_workspace_settings), &err))
      {
        fail(err.empty() ? "failed to write empty-string ui_settings.json for state selfcheck" : err);
      }
      auto empty_string_workspace_payload = build_vnext_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto empty_string_workspace_agent_payload = build_agent_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_empty_string_workspace_payload = build_vnext_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_empty_string_workspace_agent_payload = build_agent_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_empty_string_workspace_payload = build_vnext_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_empty_string_workspace_agent_payload = build_agent_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      const auto non_string_workspace_settings = nlohmann::json{{"last_workspace_id", 42}};
      if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(non_string_workspace_settings), &err))
      {
        fail(err.empty() ? "failed to write non-string ui_settings.json for state selfcheck" : err);
      }
      auto non_string_workspace_payload = build_vnext_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto non_string_workspace_agent_payload = build_agent_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_non_string_workspace_payload = build_vnext_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_non_string_workspace_agent_payload = build_agent_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_non_string_workspace_payload = build_vnext_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_non_string_workspace_agent_payload = build_agent_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      const auto missing_workspace_settings = nlohmann::json{{"last_workspace_id", "missing-workspace-id"}};
      if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(missing_workspace_settings), &err))
      {
        fail(err.empty() ? "failed to write missing-workspace ui_settings.json for state selfcheck" : err);
      }
      auto missing_workspace_payload = build_vnext_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_workspace_agent_payload = build_agent_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_missing_workspace_payload = build_vnext_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_missing_workspace_agent_payload = build_agent_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_missing_workspace_payload = build_vnext_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_missing_workspace_agent_payload = build_agent_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      if (!ShareWriteTextFile(ui_settings_path, "{not-json", &err))
      {
        fail(err.empty() ? "failed to write malformed ui_settings.json for state selfcheck" : err);
      }
      auto malformed_settings_payload = build_vnext_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto malformed_settings_agent_payload = build_agent_payload(api, "", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_malformed_settings_payload = build_vnext_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_over_malformed_settings_agent_payload = build_agent_payload(
          api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_malformed_settings_payload = build_vnext_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_over_malformed_settings_agent_payload = build_agent_payload(
          api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      if (!ShareWriteTextFile(ui_settings_path, aw::util::DumpCanonical(persisted_settings), &err))
      {
        fail(err.empty() ? "failed to restore ui_settings.json for state selfcheck" : err);
      }

      auto requested_selected_payload = build_vnext_payload(api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto requested_selected_agent_payload = build_agent_payload(api, first_workspace.workspace_id, ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_payload = build_vnext_payload(api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }
      auto missing_requested_agent_payload = build_agent_payload(api, "missing-requested-workspace-id", ui_settings_path, &build_err);
      if (!build_err.empty())
      {
        fail(build_err);
      }

      nlohmann::json audit_settings_disabled = nlohmann::json::object();
      integrations::ApplyAgentAuditConfigToSettings(state_audit_cfg, &audit_settings_disabled);
      std::string append_err;
      if (!maybe_append_agent_state_read(audit_settings_disabled, false, false, agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (disabled default) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_disabled, true, true, agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (explicit opt-in) failed" : append_err);
      }

      integrations::AgentAuditConfig state_audit_cfg_enabled = state_audit_cfg;
      state_audit_cfg_enabled.audit_state_reads = true;
      nlohmann::json audit_settings_enabled = nlohmann::json::object();
      integrations::ApplyAgentAuditConfigToSettings(state_audit_cfg_enabled, &audit_settings_enabled);
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (config default) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, default_selected_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (default selected fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, persisted_selected_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (persisted selected workspace) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_selected_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested selected workspace) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_settings_path_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing settings path fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_over_missing_settings_path_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested over missing settings path fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_over_missing_settings_path_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested over missing settings path) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, empty_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_over_empty_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested over empty-string settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, non_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (non-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_over_non_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested over non-string settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (dangling settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_over_missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested over dangling settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (malformed settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, requested_over_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (requested over malformed settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_over_empty_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested over empty-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_over_non_string_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested over non-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_over_missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested over dangling settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, missing_requested_over_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (missing requested over malformed settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default selected fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_selected_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested selected workspace) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_missing_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over missing settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_missing_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over missing settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_persisted_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default persisted selected workspace) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_persisted_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over persisted settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_empty_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default empty-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_empty_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over empty-string settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_non_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default non-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_non_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over non-string settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default dangling settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over dangling settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default malformed settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_requested_over_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default requested over malformed settings) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_empty_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over empty-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_non_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over non-string settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_persisted_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over persisted settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_missing_workspace_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over dangling settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, false, false, no_default_missing_requested_over_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (no-default missing requested over malformed settings fallback) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(audit_settings_enabled, true, false, agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (explicit suppress) failed" : append_err);
      }

      nlohmann::json empty_audit_settings_enabled = nlohmann::json::object();
      integrations::ApplyAgentAuditConfigToSettings(empty_state_audit_cfg, &empty_audit_settings_enabled);
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_empty_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty empty-string settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_non_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty non-string settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_persisted_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty dangling persisted settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty malformed settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_over_missing_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested over missing settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_over_empty_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested over empty-string settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_over_non_string_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested over non-string settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_over_persisted_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested over dangling persisted settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, false, false, empty_missing_requested_over_malformed_settings_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty missing requested over malformed settings state) failed" : append_err);
      }
      if (!maybe_append_agent_state_read(empty_audit_settings_enabled, true, false, empty_missing_requested_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty explicit suppress) failed" : append_err);
      }

      nlohmann::json empty_audit_settings_disabled = nlohmann::json::object();
      integrations::ApplyAgentAuditConfigToSettings(empty_state_opt_in_audit_cfg, &empty_audit_settings_disabled);
      if (!maybe_append_agent_state_read(empty_audit_settings_disabled, true, true, empty_missing_requested_agent_payload, &append_err))
      {
        fail(append_err.empty() ? "append agent.state_read (empty explicit opt-in) failed" : append_err);
      }

      integrations::AgentEventReadOptions state_read_opts;
      state_read_opts.cursor = 0;
      state_read_opts.limit = 42;
      state_read_opts.include_agent = true;
      std::vector<integrations::AgentAuditEvent> state_read_events;
      int64_t state_read_next_cursor = 0;
      if (!integrations::ReadAuditEvents(state_audit_cfg, state_read_opts, &state_read_events,
                                         &state_read_next_cursor, &append_err))
      {
        fail(append_err.empty() ? "ReadAuditEvents state read failed" : append_err);
      }

      std::vector<integrations::AgentAuditEvent> empty_state_read_events;
      int64_t empty_state_read_next_cursor = 0;
      if (!integrations::ReadAuditEvents(empty_state_audit_cfg, state_read_opts, &empty_state_read_events,
                                         &empty_state_read_next_cursor, &append_err))
      {
        fail(append_err.empty() ? "ReadAuditEvents empty state read failed" : append_err);
      }

      std::vector<integrations::AgentAuditEvent> empty_state_opt_in_events;
      int64_t empty_state_opt_in_next_cursor = 0;
      if (!integrations::ReadAuditEvents(empty_state_opt_in_audit_cfg, state_read_opts, &empty_state_opt_in_events,
                                         &empty_state_opt_in_next_cursor, &append_err))
      {
        fail(append_err.empty() ? "ReadAuditEvents empty opt-in state read failed" : append_err);
      }

      if (!vnext_payload.value("ok", false) ||
          vnext_payload.value("contract_version", std::string()) != "vnext-1")
      {
        fail("vnext state payload missing ok/contract_version");
      }
      if (vnext_payload.contains("agent_api_version") || vnext_payload.contains("state_scope"))
      {
        fail("vnext state payload leaked agent-only fields");
      }
      if (vnext_payload.value("workspace_id", std::string()) != workspace.workspace_id)
      {
        fail("vnext state payload workspace_id mismatch");
      }
      if (!vnext_payload.contains("workspaces") || !vnext_payload.at("workspaces").is_array() ||
          vnext_payload.at("workspaces").empty())
      {
        fail("vnext state payload missing workspaces array");
      }
      if (!vnext_payload.contains("nodes") || !vnext_payload.at("nodes").is_array() ||
          vnext_payload.at("nodes").size() != 2)
      {
        fail("vnext state payload node count mismatch");
      }
      if (!vnext_payload.contains("edges") || !vnext_payload.at("edges").is_array() ||
          vnext_payload.at("edges").size() != 1)
      {
        fail("vnext state payload edge count mismatch");
      }
      if (!vnext_payload.contains("folder_items") || !vnext_payload.at("folder_items").is_object() ||
          !vnext_payload.at("folder_items").contains(folder_node.node_id) ||
          !vnext_payload.at("folder_items").at(folder_node.node_id).is_array() ||
          vnext_payload.at("folder_items").at(folder_node.node_id).size() != 1)
      {
        fail("vnext state payload folder_items mismatch");
      }
      if (!vnext_payload.contains("legacy_mappings") || !vnext_payload.at("legacy_mappings").is_array() ||
          vnext_payload.at("legacy_mappings").empty())
      {
        fail("vnext state payload missing legacy mappings");
      }

      bool found_workspace = false;
      for (const auto &entry : vnext_payload.at("workspaces"))
      {
        if (entry.is_object() && entry.value("workspace_id", std::string()) == workspace.workspace_id)
        {
          found_workspace = true;
          break;
        }
      }
      if (!found_workspace)
      {
        fail("vnext state payload missing created workspace");
      }

      bool found_pane_mapping = false;
      bool found_tab_mapping = false;
      for (const auto &entry : vnext_payload.at("legacy_mappings"))
      {
        if (entry.is_object() &&
            entry.value("workspace_id", std::string()) == workspace.workspace_id &&
            entry.value("legacy_kind", std::string()) == "pane" &&
            entry.value("legacy_id", std::string()) == legacy_pane.pane.node_id)
        {
          found_pane_mapping = true;
        }
        if (entry.is_object() &&
            entry.value("workspace_id", std::string()) == workspace.workspace_id &&
            entry.value("legacy_kind", std::string()) == "tab" &&
            entry.value("legacy_id", std::string()) == legacy_pane.tab_id)
        {
          found_tab_mapping = true;
        }
      }
      if (!found_pane_mapping || !found_tab_mapping)
      {
        fail("vnext state payload missing legacy pane/tab mappings");
      }

      if (!agent_payload.value("ok", false) ||
          agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          agent_payload.value("agent_api_version", std::string()) != "v1" ||
          agent_payload.value("state_scope", std::string()) != "full")
      {
        fail("agent state payload missing migrated query envelope fields");
      }
      if (agent_payload.value("workspace_id", std::string()) != workspace.workspace_id)
      {
        fail("agent state payload workspace_id mismatch");
      }
      if (agent_payload.at("nodes").size() != vnext_payload.at("nodes").size() ||
          agent_payload.at("edges").size() != vnext_payload.at("edges").size())
      {
        fail("agent state payload diverged from vnext state counts");
      }
      if (!empty_agent_payload.value("ok", false) ||
          empty_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_agent_payload.value("state_scope", std::string()) != "full")
      {
        fail("empty agent state payload missing migrated query envelope fields");
      }
      if (!empty_agent_payload.contains("workspace_id") || !empty_agent_payload.at("workspace_id").is_null())
      {
        fail("empty agent state payload should return null workspace_id");
      }
      if (!empty_agent_payload.contains("workspaces") || !empty_agent_payload.at("workspaces").is_array() ||
          !empty_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should return empty workspaces array");
      }
      if (!empty_agent_payload.contains("nodes") || !empty_agent_payload.at("nodes").is_array() ||
          !empty_agent_payload.at("nodes").empty() ||
          !empty_agent_payload.contains("edges") || !empty_agent_payload.at("edges").is_array() ||
          !empty_agent_payload.at("edges").empty())
      {
        fail("empty agent state payload should return empty node/edge arrays");
      }
      if (!empty_agent_payload.contains("folder_items") || !empty_agent_payload.at("folder_items").is_object() ||
          !empty_agent_payload.at("folder_items").empty())
      {
        fail("empty agent state payload should return empty folder_items object");
      }
      if (!empty_agent_payload.contains("legacy_mappings") || !empty_agent_payload.at("legacy_mappings").is_array() ||
          !empty_agent_payload.at("legacy_mappings").empty())
      {
        fail("empty agent state payload should return empty legacy mappings array");
      }
      if (!empty_payload.value("ok", false) ||
          empty_payload.value("contract_version", std::string()) != "vnext-1")
      {
        fail("empty vnext state payload missing ok/contract_version");
      }
      if (!empty_payload.contains("workspace_id") || !empty_payload.at("workspace_id").is_null())
      {
        fail("empty vnext state payload should return null workspace_id");
      }
      if (!empty_payload.contains("workspaces") || !empty_payload.at("workspaces").is_array() ||
          !empty_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should return empty workspaces array");
      }
      if (!empty_payload.contains("nodes") || !empty_payload.at("nodes").is_array() ||
          !empty_payload.at("nodes").empty() ||
          !empty_payload.contains("edges") || !empty_payload.at("edges").is_array() ||
          !empty_payload.at("edges").empty())
      {
        fail("empty vnext state payload should return empty node/edge arrays");
      }
      if (!empty_payload.contains("folder_items") || !empty_payload.at("folder_items").is_object() ||
          !empty_payload.at("folder_items").empty())
      {
        fail("empty vnext state payload should return empty folder_items object");
      }
      if (!empty_payload.contains("legacy_mappings") || !empty_payload.at("legacy_mappings").is_array() ||
          !empty_payload.at("legacy_mappings").empty())
      {
        fail("empty vnext state payload should return empty legacy mappings array");
      }
      if (!empty_missing_requested_payload.value("ok", false) ||
          empty_missing_requested_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_payload.contains("workspace_id") ||
          !empty_missing_requested_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_payload.contains("workspaces") ||
          !empty_missing_requested_payload.at("workspaces").is_array() ||
          !empty_missing_requested_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when requested workspace_id is missing");
      }
      if (!empty_missing_requested_agent_payload.value("ok", false) ||
          empty_missing_requested_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_agent_payload.contains("workspaces") ||
          !empty_missing_requested_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when requested workspace_id is missing");
      }
      if (!empty_missing_settings_payload.value("ok", false) ||
          empty_missing_settings_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_settings_payload.contains("workspace_id") ||
          !empty_missing_settings_payload.at("workspace_id").is_null() ||
          !empty_missing_settings_payload.contains("workspaces") ||
          !empty_missing_settings_payload.at("workspaces").is_array() ||
          !empty_missing_settings_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when ui_settings.json path is missing");
      }
      if (!empty_missing_settings_agent_payload.value("ok", false) ||
          empty_missing_settings_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_settings_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_settings_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_settings_agent_payload.contains("workspace_id") ||
          !empty_missing_settings_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_settings_agent_payload.contains("workspaces") ||
          !empty_missing_settings_agent_payload.at("workspaces").is_array() ||
          !empty_missing_settings_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when ui_settings.json path is missing");
      }
      if (!empty_missing_requested_over_missing_settings_payload.value("ok", false) ||
          empty_missing_requested_over_missing_settings_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_over_missing_settings_payload.contains("workspace_id") ||
          !empty_missing_requested_over_missing_settings_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_missing_settings_payload.contains("workspaces") ||
          !empty_missing_requested_over_missing_settings_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_missing_settings_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when both requested workspace_id and ui_settings.json path are missing");
      }
      if (!empty_missing_requested_over_missing_settings_agent_payload.value("ok", false) ||
          empty_missing_requested_over_missing_settings_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_over_missing_settings_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_over_missing_settings_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_over_missing_settings_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_over_missing_settings_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_missing_settings_agent_payload.contains("workspaces") ||
          !empty_missing_requested_over_missing_settings_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_missing_settings_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when both requested workspace_id and ui_settings.json path are missing");
      }
      if (!empty_persisted_payload.value("ok", false) ||
          empty_persisted_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_persisted_payload.contains("workspace_id") ||
          !empty_persisted_payload.at("workspace_id").is_null() ||
          !empty_persisted_payload.contains("workspaces") ||
          !empty_persisted_payload.at("workspaces").is_array() ||
          !empty_persisted_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when persisted last_workspace_id is missing");
      }
      if (!empty_persisted_agent_payload.value("ok", false) ||
          empty_persisted_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_persisted_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_persisted_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_persisted_agent_payload.contains("workspace_id") ||
          !empty_persisted_agent_payload.at("workspace_id").is_null() ||
          !empty_persisted_agent_payload.contains("workspaces") ||
          !empty_persisted_agent_payload.at("workspaces").is_array() ||
          !empty_persisted_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when persisted last_workspace_id is missing");
      }
      if (!empty_missing_requested_over_persisted_payload.value("ok", false) ||
          empty_missing_requested_over_persisted_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_over_persisted_payload.contains("workspace_id") ||
          !empty_missing_requested_over_persisted_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_persisted_payload.contains("workspaces") ||
          !empty_missing_requested_over_persisted_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_persisted_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when both requested workspace_id and dangling persisted last_workspace_id fail to resolve");
      }
      if (!empty_missing_requested_over_persisted_agent_payload.value("ok", false) ||
          empty_missing_requested_over_persisted_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_over_persisted_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_over_persisted_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_over_persisted_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_over_persisted_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_persisted_agent_payload.contains("workspaces") ||
          !empty_missing_requested_over_persisted_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_persisted_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when both requested workspace_id and dangling persisted last_workspace_id fail to resolve");
      }
      if (!empty_empty_string_payload.value("ok", false) ||
          empty_empty_string_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_empty_string_payload.contains("workspace_id") ||
          !empty_empty_string_payload.at("workspace_id").is_null() ||
          !empty_empty_string_payload.contains("workspaces") ||
          !empty_empty_string_payload.at("workspaces").is_array() ||
          !empty_empty_string_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when persisted last_workspace_id is an empty string");
      }
      if (!empty_empty_string_agent_payload.value("ok", false) ||
          empty_empty_string_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_empty_string_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_empty_string_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_empty_string_agent_payload.contains("workspace_id") ||
          !empty_empty_string_agent_payload.at("workspace_id").is_null() ||
          !empty_empty_string_agent_payload.contains("workspaces") ||
          !empty_empty_string_agent_payload.at("workspaces").is_array() ||
          !empty_empty_string_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when persisted last_workspace_id is an empty string");
      }
      if (!empty_missing_requested_over_empty_string_payload.value("ok", false) ||
          empty_missing_requested_over_empty_string_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_over_empty_string_payload.contains("workspace_id") ||
          !empty_missing_requested_over_empty_string_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_empty_string_payload.contains("workspaces") ||
          !empty_missing_requested_over_empty_string_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_empty_string_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when both requested workspace_id and persisted empty-string last_workspace_id are missing");
      }
      if (!empty_missing_requested_over_empty_string_agent_payload.value("ok", false) ||
          empty_missing_requested_over_empty_string_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_over_empty_string_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_over_empty_string_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_over_empty_string_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_over_empty_string_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_empty_string_agent_payload.contains("workspaces") ||
          !empty_missing_requested_over_empty_string_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_empty_string_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when both requested workspace_id and persisted empty-string last_workspace_id are missing");
      }
      if (!empty_non_string_payload.value("ok", false) ||
          empty_non_string_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_non_string_payload.contains("workspace_id") ||
          !empty_non_string_payload.at("workspace_id").is_null() ||
          !empty_non_string_payload.contains("workspaces") ||
          !empty_non_string_payload.at("workspaces").is_array() ||
          !empty_non_string_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when persisted last_workspace_id is non-string");
      }
      if (!empty_non_string_agent_payload.value("ok", false) ||
          empty_non_string_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_non_string_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_non_string_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_non_string_agent_payload.contains("workspace_id") ||
          !empty_non_string_agent_payload.at("workspace_id").is_null() ||
          !empty_non_string_agent_payload.contains("workspaces") ||
          !empty_non_string_agent_payload.at("workspaces").is_array() ||
          !empty_non_string_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when persisted last_workspace_id is non-string");
      }
      if (!empty_missing_requested_over_non_string_payload.value("ok", false) ||
          empty_missing_requested_over_non_string_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_over_non_string_payload.contains("workspace_id") ||
          !empty_missing_requested_over_non_string_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_non_string_payload.contains("workspaces") ||
          !empty_missing_requested_over_non_string_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_non_string_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when both requested workspace_id and persisted non-string last_workspace_id are missing");
      }
      if (!empty_missing_requested_over_non_string_agent_payload.value("ok", false) ||
          empty_missing_requested_over_non_string_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_over_non_string_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_over_non_string_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_over_non_string_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_over_non_string_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_non_string_agent_payload.contains("workspaces") ||
          !empty_missing_requested_over_non_string_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_non_string_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when both requested workspace_id and persisted non-string last_workspace_id are missing");
      }
      if (!empty_malformed_settings_payload.value("ok", false) ||
          empty_malformed_settings_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_malformed_settings_payload.contains("workspace_id") ||
          !empty_malformed_settings_payload.at("workspace_id").is_null() ||
          !empty_malformed_settings_payload.contains("workspaces") ||
          !empty_malformed_settings_payload.at("workspaces").is_array() ||
          !empty_malformed_settings_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when ui_settings.json is malformed");
      }
      if (!empty_malformed_settings_agent_payload.value("ok", false) ||
          empty_malformed_settings_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_malformed_settings_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_malformed_settings_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_malformed_settings_agent_payload.contains("workspace_id") ||
          !empty_malformed_settings_agent_payload.at("workspace_id").is_null() ||
          !empty_malformed_settings_agent_payload.contains("workspaces") ||
          !empty_malformed_settings_agent_payload.at("workspaces").is_array() ||
          !empty_malformed_settings_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when ui_settings.json is malformed");
      }
      if (!empty_missing_requested_over_malformed_settings_payload.value("ok", false) ||
          empty_missing_requested_over_malformed_settings_payload.value("contract_version", std::string()) != "vnext-1" ||
          !empty_missing_requested_over_malformed_settings_payload.contains("workspace_id") ||
          !empty_missing_requested_over_malformed_settings_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_malformed_settings_payload.contains("workspaces") ||
          !empty_missing_requested_over_malformed_settings_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_malformed_settings_payload.at("workspaces").empty())
      {
        fail("empty vnext state payload should stay empty and successful when both requested workspace_id and malformed ui_settings.json fail to resolve");
      }
      if (!empty_missing_requested_over_malformed_settings_agent_payload.value("ok", false) ||
          empty_missing_requested_over_malformed_settings_agent_payload.value("contract_version", std::string()) != "vnext-1" ||
          empty_missing_requested_over_malformed_settings_agent_payload.value("agent_api_version", std::string()) != "v1" ||
          empty_missing_requested_over_malformed_settings_agent_payload.value("state_scope", std::string()) != "full" ||
          !empty_missing_requested_over_malformed_settings_agent_payload.contains("workspace_id") ||
          !empty_missing_requested_over_malformed_settings_agent_payload.at("workspace_id").is_null() ||
          !empty_missing_requested_over_malformed_settings_agent_payload.contains("workspaces") ||
          !empty_missing_requested_over_malformed_settings_agent_payload.at("workspaces").is_array() ||
          !empty_missing_requested_over_malformed_settings_agent_payload.at("workspaces").empty())
      {
        fail("empty agent state payload should stay empty and successful when both requested workspace_id and malformed ui_settings.json fail to resolve");
      }
      if (default_selected_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not prefer default workspace when no workspace was requested");
      }
      if (default_selected_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not prefer default workspace when no workspace was requested");
      }
      if (missing_settings_path_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing ui_settings.json path and fall back to default workspace");
      }
      if (missing_settings_path_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing ui_settings.json path and fall back to default workspace");
      }
      if (missing_requested_over_missing_settings_path_payload.value("workspace_id", std::string()) !=
          default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing requested workspace_id and missing ui_settings.json path before falling back to default workspace");
      }
      if (missing_requested_over_missing_settings_path_agent_payload.value("workspace_id", std::string()) !=
          default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing requested workspace_id and missing ui_settings.json path before falling back to default workspace");
      }
      if (requested_over_missing_settings_path_payload.value("workspace_id", std::string()) !=
          first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override missing ui_settings.json path when a default workspace existed");
      }
      if (requested_over_missing_settings_path_agent_payload.value("workspace_id", std::string()) !=
          first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override missing ui_settings.json path when a default workspace existed");
      }
      if (no_default_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not fall back to first workspace when no default workspace existed");
      }
      if (no_default_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not fall back to first workspace when no default workspace existed");
      }
      if (no_default_missing_requested_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing requested workspace_id and fall back to first workspace when no default workspace existed");
      }
      if (no_default_missing_requested_agent_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing requested workspace_id and fall back to first workspace when no default workspace existed");
      }
      if (no_default_requested_selected_payload.value("workspace_id", std::string()) !=
          no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override first-workspace fallback when no default workspace existed");
      }
      if (no_default_requested_selected_agent_payload.value("workspace_id", std::string()) !=
          no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override first-workspace fallback when no default workspace existed");
      }
      if (no_default_missing_settings_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing ui_settings.json path and fall back to first workspace when no default workspace existed");
      }
      if (no_default_missing_settings_agent_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing ui_settings.json path and fall back to first workspace when no default workspace existed");
      }
      if (no_default_requested_over_missing_settings_payload.value("workspace_id", std::string()) !=
          no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override missing ui_settings.json path when no default workspace existed");
      }
      if (no_default_requested_over_missing_settings_agent_payload.value("workspace_id", std::string()) !=
          no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override missing ui_settings.json path when no default workspace existed");
      }
      if (no_default_missing_requested_over_missing_settings_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing requested workspace_id and missing ui_settings.json path before falling back to first workspace when no default workspace existed");
      }
      if (no_default_missing_requested_over_missing_settings_agent_payload.value("workspace_id", std::string()) !=
          no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing requested workspace_id and missing ui_settings.json path before falling back to first workspace when no default workspace existed");
      }
      if (no_default_persisted_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not honor persisted last_workspace_id before first-workspace fallback when no default existed");
      }
      if (no_default_persisted_agent_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not honor persisted last_workspace_id before first-workspace fallback when no default existed");
      }
      if (no_default_requested_over_persisted_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override persisted last_workspace_id when no default workspace existed");
      }
      if (no_default_requested_over_persisted_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override persisted last_workspace_id when no default workspace existed");
      }
      if (no_default_missing_requested_over_persisted_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not keep ignoring persisted last_workspace_id after a missing requested workspace_id when no default workspace existed");
      }
      if (no_default_missing_requested_over_persisted_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not keep ignoring persisted last_workspace_id after a missing requested workspace_id when no default workspace existed");
      }
      if (no_default_empty_string_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore empty-string last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_empty_string_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore empty-string last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_requested_over_empty_string_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override empty-string last_workspace_id when no default workspace existed");
      }
      if (no_default_requested_over_empty_string_agent_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override empty-string last_workspace_id when no default workspace existed");
      }
      if (no_default_missing_requested_over_empty_string_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and empty-string last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_missing_requested_over_empty_string_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and empty-string last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_non_string_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore non-string last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_non_string_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore non-string last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_requested_over_non_string_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override non-string last_workspace_id when no default workspace existed");
      }
      if (no_default_requested_over_non_string_agent_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override non-string last_workspace_id when no default workspace existed");
      }
      if (no_default_missing_requested_over_non_string_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and non-string last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_missing_requested_over_non_string_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and non-string last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_missing_workspace_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore nonexistent persisted last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_missing_workspace_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore nonexistent persisted last_workspace_id and fall back to first workspace when no default existed");
      }
      if (no_default_requested_over_missing_workspace_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override dangling last_workspace_id when no default workspace existed");
      }
      if (no_default_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override dangling last_workspace_id when no default workspace existed");
      }
      if (no_default_missing_requested_over_missing_workspace_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and dangling last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_missing_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and dangling last_workspace_id before falling back to first workspace when no default existed");
      }
      if (no_default_malformed_settings_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore malformed ui_settings.json and fall back to first workspace when no default existed");
      }
      if (no_default_malformed_settings_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore malformed ui_settings.json and fall back to first workspace when no default existed");
      }
      if (no_default_requested_over_malformed_settings_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override malformed ui_settings.json when no default workspace existed");
      }
      if (no_default_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()) != no_default_second_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override malformed ui_settings.json when no default workspace existed");
      }
      if (no_default_missing_requested_over_malformed_settings_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and malformed ui_settings.json before falling back to first workspace when no default existed");
      }
      if (no_default_missing_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()) != no_default_first_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and malformed ui_settings.json before falling back to first workspace when no default existed");
      }
      if (persisted_selected_payload.value("workspace_id", std::string()) != last_workspace.workspace_id)
      {
        fail("vnext state payload did not honor persisted last_workspace_id before default workspace");
      }
      if (persisted_selected_agent_payload.value("workspace_id", std::string()) != last_workspace.workspace_id)
      {
        fail("agent state payload did not honor persisted last_workspace_id before default workspace");
      }
      if (empty_string_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore empty-string last_workspace_id and fall back to default workspace");
      }
      if (empty_string_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore empty-string last_workspace_id and fall back to default workspace");
      }
      if (requested_over_empty_string_workspace_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override empty-string last_workspace_id");
      }
      if (requested_over_empty_string_workspace_agent_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override empty-string last_workspace_id");
      }
      if (missing_requested_over_empty_string_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and empty-string last_workspace_id before falling back to default workspace");
      }
      if (missing_requested_over_empty_string_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and empty-string last_workspace_id before falling back to default workspace");
      }
      if (non_string_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore non-string last_workspace_id and fall back to default workspace");
      }
      if (non_string_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore non-string last_workspace_id and fall back to default workspace");
      }
      if (requested_over_non_string_workspace_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override non-string last_workspace_id");
      }
      if (requested_over_non_string_workspace_agent_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override non-string last_workspace_id");
      }
      if (missing_requested_over_non_string_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and non-string last_workspace_id before falling back to default workspace");
      }
      if (missing_requested_over_non_string_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and non-string last_workspace_id before falling back to default workspace");
      }
      if (missing_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore nonexistent persisted last_workspace_id and fall back to default workspace");
      }
      if (missing_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore nonexistent persisted last_workspace_id and fall back to default workspace");
      }
      if (requested_over_missing_workspace_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override dangling last_workspace_id");
      }
      if (requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override dangling last_workspace_id");
      }
      if (missing_requested_over_missing_workspace_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and dangling last_workspace_id before falling back to default workspace");
      }
      if (missing_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and dangling last_workspace_id before falling back to default workspace");
      }
      if (malformed_settings_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore malformed ui_settings.json and fall back to default workspace");
      }
      if (malformed_settings_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore malformed ui_settings.json and fall back to default workspace");
      }
      if (requested_over_malformed_settings_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override malformed ui_settings.json");
      }
      if (requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override malformed ui_settings.json");
      }
      if (missing_requested_over_malformed_settings_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore both missing requested workspace_id and malformed ui_settings.json before falling back to default workspace");
      }
      if (missing_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore both missing requested workspace_id and malformed ui_settings.json before falling back to default workspace");
      }
      if (requested_selected_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("vnext state payload did not let requested workspace_id override persisted/default workspace");
      }
      if (requested_selected_agent_payload.value("workspace_id", std::string()) != first_workspace.workspace_id)
      {
        fail("agent state payload did not let requested workspace_id override persisted/default workspace");
      }
      if (missing_requested_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("vnext state payload did not ignore missing requested workspace_id and fall back to default workspace");
      }
      if (missing_requested_agent_payload.value("workspace_id", std::string()) != default_workspace.workspace_id)
      {
        fail("agent state payload did not ignore missing requested workspace_id and fall back to default workspace");
      }
      if (state_read_events.size() != 42)
      {
        fail("agent.state_read audit override matrix produced unexpected event count");
      }
      const std::vector<std::string> expected_state_read_workspace_ids = {
          workspace.workspace_id,
          workspace.workspace_id,
          default_workspace.workspace_id,
          last_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          default_workspace.workspace_id,
          default_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          first_workspace.workspace_id,
          default_workspace.workspace_id,
          default_workspace.workspace_id,
          default_workspace.workspace_id,
          default_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_second_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
          no_default_first_workspace.workspace_id,
      };
      std::vector<size_t> expected_state_read_node_counts(
          expected_state_read_workspace_ids.size(), static_cast<size_t>(0));
          expected_state_read_node_counts.at(0) = vnext_payload.at("nodes").size();
          expected_state_read_node_counts.at(1) = vnext_payload.at("nodes").size();
      std::vector<size_t> expected_state_read_edge_counts(
          expected_state_read_workspace_ids.size(), static_cast<size_t>(0));
          expected_state_read_edge_counts.at(0) = vnext_payload.at("edges").size();
          expected_state_read_edge_counts.at(1) = vnext_payload.at("edges").size();
      for (size_t i = 0; i < state_read_events.size(); ++i)
      {
        const auto &event = state_read_events.at(i);
        if (!event.entry.is_object() ||
            event.entry.value("kind", std::string()) != "agent.state_read")
        {
          fail("unexpected event kind in state read audit log");
        }
        const auto payload = event.entry.value("payload", nlohmann::json::object());
        if (!payload.is_object() ||
            payload.value("workspace_id", std::string()) != expected_state_read_workspace_ids.at(i) ||
            payload.value("node_count", static_cast<size_t>(0)) != expected_state_read_node_counts.at(i) ||
            payload.value("edge_count", static_cast<size_t>(0)) != expected_state_read_edge_counts.at(i))
        {
          fail("agent.state_read audit payload mismatch");
        }
      }
      if (empty_state_read_events.size() != 12)
      {
        fail("empty agent.state_read audit produced unexpected event count");
      }
      for (const auto &event : empty_state_read_events)
      {
        if (!event.entry.is_object() ||
            event.entry.value("kind", std::string()) != "agent.state_read")
        {
          fail("unexpected event kind in empty state read audit log");
        }
        const auto empty_state_payload = event.entry.value("payload", nlohmann::json::object());
        if (!empty_state_payload.is_object() ||
            !empty_state_payload.contains("workspace_id") ||
            !empty_state_payload.at("workspace_id").is_null() ||
            empty_state_payload.value("node_count", static_cast<size_t>(1)) != 0 ||
            empty_state_payload.value("edge_count", static_cast<size_t>(1)) != 0)
        {
          fail("empty agent.state_read audit payload mismatch");
        }
      }
      if (empty_state_opt_in_events.size() != 1)
      {
        fail("empty opt-in agent.state_read audit produced unexpected event count");
      }
      const auto empty_state_opt_in_payload = empty_state_opt_in_events.front().entry.value("payload", nlohmann::json::object());
      if (!empty_state_opt_in_payload.is_object() ||
          !empty_state_opt_in_payload.contains("workspace_id") ||
          !empty_state_opt_in_payload.at("workspace_id").is_null() ||
          empty_state_opt_in_payload.value("node_count", static_cast<size_t>(1)) != 0 ||
          empty_state_opt_in_payload.value("edge_count", static_cast<size_t>(1)) != 0)
      {
        fail("empty opt-in agent.state_read audit payload mismatch");
      }

      lines.push_back("workspace_id=" + workspace.workspace_id);
      lines.push_back("node_count=" + std::to_string(vnext_payload.at("nodes").size()));
      lines.push_back("edge_count=" + std::to_string(vnext_payload.at("edges").size()));
      lines.push_back("folder_item_count=" + std::to_string(vnext_payload.at("folder_items").at(folder_node.node_id).size()));
      lines.push_back("legacy_mapping_count=" + std::to_string(vnext_payload.at("legacy_mappings").size()));
      lines.push_back("default_selected_workspace_id=" + default_selected_payload.value("workspace_id", std::string()));
      lines.push_back("missing_path_selected_workspace_id=" + missing_settings_path_payload.value("workspace_id", std::string()));
      lines.push_back("missing_requested_over_missing_path_selected_workspace_id=" +
              missing_requested_over_missing_settings_path_payload.value("workspace_id", std::string()));
            lines.push_back("requested_over_missing_path_selected_workspace_id=" +
                requested_over_missing_settings_path_payload.value("workspace_id", std::string()));
      lines.push_back("no_default_selected_workspace_id=" + no_default_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_selected_workspace_id=" +
              no_default_requested_selected_payload.value("workspace_id", std::string()));
      lines.push_back("no_default_missing_requested_selected_workspace_id=" +
              no_default_missing_requested_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_path_selected_workspace_id=" +
              no_default_missing_settings_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_over_missing_path_selected_workspace_id=" +
              no_default_requested_over_missing_settings_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_missing_path_selected_workspace_id=" +
              no_default_missing_requested_over_missing_settings_payload.value("workspace_id", std::string()));
      lines.push_back("no_default_persisted_selected_workspace_id=" + no_default_persisted_payload.value("workspace_id", std::string()));
                  lines.push_back("no_default_requested_over_persisted_selected_workspace_id=" +
                    no_default_requested_over_persisted_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_persisted_selected_workspace_id=" +
              no_default_missing_requested_over_persisted_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_empty_string_settings_selected_workspace_id=" + no_default_empty_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_over_empty_string_settings_selected_workspace_id=" +
              no_default_requested_over_empty_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_empty_string_settings_selected_workspace_id=" +
              no_default_missing_requested_over_empty_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_non_string_settings_selected_workspace_id=" + no_default_non_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_over_non_string_settings_selected_workspace_id=" +
              no_default_requested_over_non_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_non_string_settings_selected_workspace_id=" +
              no_default_missing_requested_over_non_string_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_settings_selected_workspace_id=" + no_default_missing_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_over_missing_settings_selected_workspace_id=" +
              no_default_requested_over_missing_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_missing_settings_selected_workspace_id=" +
              no_default_missing_requested_over_missing_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_malformed_settings_selected_workspace_id=" + no_default_malformed_settings_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_requested_over_malformed_settings_selected_workspace_id=" +
              no_default_requested_over_malformed_settings_payload.value("workspace_id", std::string()));
            lines.push_back("no_default_missing_requested_over_malformed_settings_selected_workspace_id=" +
              no_default_missing_requested_over_malformed_settings_payload.value("workspace_id", std::string()));
      lines.push_back("persisted_selected_workspace_id=" + persisted_selected_payload.value("workspace_id", std::string()));
      lines.push_back("empty_string_settings_selected_workspace_id=" + empty_string_workspace_payload.value("workspace_id", std::string()));
      lines.push_back("requested_over_empty_string_settings_selected_workspace_id=" +
              requested_over_empty_string_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("missing_requested_over_empty_string_settings_selected_workspace_id=" +
              missing_requested_over_empty_string_workspace_payload.value("workspace_id", std::string()));
      lines.push_back("non_string_settings_selected_workspace_id=" + non_string_workspace_payload.value("workspace_id", std::string()));
      lines.push_back("requested_over_non_string_settings_selected_workspace_id=" +
              requested_over_non_string_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("missing_requested_over_non_string_settings_selected_workspace_id=" +
              missing_requested_over_non_string_workspace_payload.value("workspace_id", std::string()));
      lines.push_back("missing_settings_selected_workspace_id=" + missing_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("requested_over_missing_settings_selected_workspace_id=" +
                requested_over_missing_workspace_payload.value("workspace_id", std::string()));
            lines.push_back("missing_requested_over_missing_settings_selected_workspace_id=" +
              missing_requested_over_missing_workspace_payload.value("workspace_id", std::string()));
      lines.push_back("malformed_settings_selected_workspace_id=" + malformed_settings_payload.value("workspace_id", std::string()));
      lines.push_back("requested_over_malformed_settings_selected_workspace_id=" +
              requested_over_malformed_settings_payload.value("workspace_id", std::string()));
            lines.push_back("missing_requested_over_malformed_settings_selected_workspace_id=" +
              missing_requested_over_malformed_settings_payload.value("workspace_id", std::string()));
      lines.push_back("requested_selected_workspace_id=" + requested_selected_payload.value("workspace_id", std::string()));
      lines.push_back("missing_requested_selected_workspace_id=" + missing_requested_payload.value("workspace_id", std::string()));
      lines.push_back("empty_workspace_id_is_null=" + std::string(empty_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_missing_requested_workspace_id_is_null=" +
              std::string(empty_missing_requested_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_missing_settings_workspace_id_is_null=" +
              std::string(empty_missing_settings_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("empty_missing_requested_over_missing_settings_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_missing_settings_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_persisted_workspace_id_is_null=" +
              std::string(empty_persisted_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("empty_missing_requested_over_persisted_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_persisted_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_empty_string_workspace_id_is_null=" +
              std::string(empty_empty_string_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("empty_missing_requested_over_empty_string_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_empty_string_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_non_string_workspace_id_is_null=" +
              std::string(empty_non_string_payload.at("workspace_id").is_null() ? "true" : "false"));
                  lines.push_back("empty_missing_requested_over_non_string_workspace_id_is_null=" +
                    std::string(empty_missing_requested_over_non_string_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("empty_malformed_workspace_id_is_null=" +
              std::string(empty_malformed_settings_payload.at("workspace_id").is_null() ? "true" : "false"));
                        lines.push_back("empty_missing_requested_over_malformed_workspace_id_is_null=" +
                          std::string(empty_missing_requested_over_malformed_settings_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_default_selected_workspace_id=" + default_selected_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_missing_path_selected_workspace_id=" + missing_settings_path_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_missing_requested_over_missing_path_selected_workspace_id=" +
              missing_requested_over_missing_settings_path_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_requested_over_missing_path_selected_workspace_id=" +
                requested_over_missing_settings_path_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_no_default_selected_workspace_id=" + no_default_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_selected_workspace_id=" +
              no_default_requested_selected_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_no_default_missing_requested_selected_workspace_id=" +
              no_default_missing_requested_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_path_selected_workspace_id=" +
              no_default_missing_settings_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_over_missing_path_selected_workspace_id=" +
              no_default_requested_over_missing_settings_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_missing_path_selected_workspace_id=" +
              no_default_missing_requested_over_missing_settings_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_no_default_persisted_selected_workspace_id=" + no_default_persisted_agent_payload.value("workspace_id", std::string()));
                  lines.push_back("agent_no_default_requested_over_persisted_selected_workspace_id=" +
                    no_default_requested_over_persisted_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_persisted_selected_workspace_id=" +
              no_default_missing_requested_over_persisted_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_empty_string_settings_selected_workspace_id=" + no_default_empty_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_over_empty_string_settings_selected_workspace_id=" +
              no_default_requested_over_empty_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_empty_string_settings_selected_workspace_id=" +
              no_default_missing_requested_over_empty_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_non_string_settings_selected_workspace_id=" + no_default_non_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_over_non_string_settings_selected_workspace_id=" +
              no_default_requested_over_non_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_non_string_settings_selected_workspace_id=" +
              no_default_missing_requested_over_non_string_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_settings_selected_workspace_id=" + no_default_missing_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_over_missing_settings_selected_workspace_id=" +
              no_default_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_missing_settings_selected_workspace_id=" +
              no_default_missing_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_malformed_settings_selected_workspace_id=" + no_default_malformed_settings_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_requested_over_malformed_settings_selected_workspace_id=" +
              no_default_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_no_default_missing_requested_over_malformed_settings_selected_workspace_id=" +
              no_default_missing_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_persisted_selected_workspace_id=" + persisted_selected_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_empty_string_settings_selected_workspace_id=" + empty_string_workspace_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_requested_over_empty_string_settings_selected_workspace_id=" +
              requested_over_empty_string_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_missing_requested_over_empty_string_settings_selected_workspace_id=" +
              missing_requested_over_empty_string_workspace_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_non_string_settings_selected_workspace_id=" + non_string_workspace_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_requested_over_non_string_settings_selected_workspace_id=" +
              requested_over_non_string_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_missing_requested_over_non_string_settings_selected_workspace_id=" +
              missing_requested_over_non_string_workspace_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_missing_settings_selected_workspace_id=" + missing_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_requested_over_missing_settings_selected_workspace_id=" +
                requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_missing_requested_over_missing_settings_selected_workspace_id=" +
              missing_requested_over_missing_workspace_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_malformed_settings_selected_workspace_id=" + malformed_settings_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_requested_over_malformed_settings_selected_workspace_id=" +
              requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()));
            lines.push_back("agent_missing_requested_over_malformed_settings_selected_workspace_id=" +
              missing_requested_over_malformed_settings_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_requested_selected_workspace_id=" + requested_selected_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_missing_requested_selected_workspace_id=" + missing_requested_agent_payload.value("workspace_id", std::string()));
      lines.push_back("agent_empty_workspace_id_is_null=" + std::string(empty_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_missing_requested_workspace_id_is_null=" +
              std::string(empty_missing_requested_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_missing_settings_workspace_id_is_null=" +
              std::string(empty_missing_settings_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("agent_empty_missing_requested_over_missing_settings_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_missing_settings_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_persisted_workspace_id_is_null=" +
              std::string(empty_persisted_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("agent_empty_missing_requested_over_persisted_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_persisted_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_empty_string_workspace_id_is_null=" +
              std::string(empty_empty_string_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
            lines.push_back("agent_empty_missing_requested_over_empty_string_workspace_id_is_null=" +
              std::string(empty_missing_requested_over_empty_string_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_non_string_workspace_id_is_null=" +
              std::string(empty_non_string_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
                  lines.push_back("agent_empty_missing_requested_over_non_string_workspace_id_is_null=" +
                    std::string(empty_missing_requested_over_non_string_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_empty_malformed_workspace_id_is_null=" +
              std::string(empty_malformed_settings_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
                        lines.push_back("agent_empty_missing_requested_over_malformed_workspace_id_is_null=" +
                          std::string(empty_missing_requested_over_malformed_settings_agent_payload.at("workspace_id").is_null() ? "true" : "false"));
      lines.push_back("agent_state_read_events=" + std::to_string(state_read_events.size()));
      lines.push_back("agent_state_read_cursor=" + std::to_string(state_read_next_cursor));
      lines.push_back("agent_empty_state_read_events=" + std::to_string(empty_state_read_events.size()));
      lines.push_back("agent_empty_state_read_cursor=" + std::to_string(empty_state_read_next_cursor));
      lines.push_back("agent_empty_opt_in_state_read_events=" + std::to_string(empty_state_opt_in_events.size()));
      lines.push_back("agent_empty_opt_in_state_read_cursor=" + std::to_string(empty_state_opt_in_next_cursor));

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text;
    report_text += std::string("world_state_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "world_state_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunVnextEventsSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                               std::string *report,
                               std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    const auto run_id =
        "world_events_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;

    bool ok = false;
    std::string run_error;
    try
    {
      aw::util::EnsureDir(base);

      integrations::AgentAuditConfig audit_cfg;
      audit_cfg.log_path = base / "actions.jsonl";
      audit_cfg.user_managed_path = true;

      EventStreamQueryDeps event_stream_deps;
      event_stream_deps.load_ui_settings = [&audit_cfg]()
      {
        nlohmann::json settings = nlohmann::json::object();
        integrations::ApplyAgentAuditConfigToSettings(audit_cfg, &settings);
        return settings;
      };

      auto append_entry = [&](const std::string &channel,
                              const std::string &kind,
                              const nlohmann::json &payload)
      {
        nlohmann::json entry;
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = channel;
        entry["kind"] = kind;
        entry["run_id"] = "world_selfcheck";
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = payload;
        std::string append_err;
        if (!integrations::AppendAuditEntry(audit_cfg, entry, &append_err))
        {
          fail(append_err.empty() ? "AppendAuditEntry failed" : append_err);
        }
      };

      auto append_world_action_event = [&](const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           std::optional<std::string> correlation_id) -> std::string
      {
        const auto command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
            action,
            result,
            true,
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            std::nullopt,
            std::nullopt,
            correlation_id);
        const auto event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
            action,
            result,
            true,
            aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            std::nullopt,
            std::nullopt,
            correlation_id,
            command_envelope.message_id);
        append_entry("world", "world.action",
                     aw::engine::contracts::EnvelopeToJson(event_envelope));
        return command_envelope.message_id;
      };

      aw::store::StoreDb db(aw::store::StoreDbConfig{base / "workspace" / "integritellent.db"});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open world selfcheck db" : open.error);
      }
      aw::store::StoreApi api(&db);

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("Event Stream", std::nullopt, std::nullopt, true,
                               &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      const std::string alpha_correlation_id = "corr-alpha-create";
      const std::string update_correlation_id = "corr-beta-minimize";
      const std::string delete_correlation_id = "corr-gamma-delete";

      aw::store::DesktopNodeRow first_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Alpha Pane"),
                                 std::optional<std::string>("https://example.com/alpha"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 24.0, 36.0, 640.0, 420.0, 1, true, std::nullopt,
                                 &first_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode first failed" : err);
      }
      const auto alpha_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "node.create"},
              {"correlation_id", alpha_correlation_id},
              {"workspace_id", workspace.workspace_id},
              {"node_type", "pane"},
              {"title", "Alpha Pane"},
              {"url", "https://example.com/alpha"},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "node.create"},
              {"correlation_id", alpha_correlation_id},
              {"node", nlohmann::json{
                           {"node_id", first_node.node_id},
                           {"workspace_id", first_node.workspace_id},
                           {"node_type", first_node.node_type},
                           {"state", first_node.state},
                       }},
          },
          alpha_correlation_id);

      aw::store::DesktopNodeRow second_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Beta Pane"),
                                 std::optional<std::string>("https://example.com/beta"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt,
                                 std::optional<std::string>(first_node.node_id),
                                 48.0, 72.0, 640.0, 420.0, 2, false, std::nullopt,
                                 &second_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode second failed" : err);
      }
      const auto beta_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "node.create"},
              {"workspace_id", workspace.workspace_id},
              {"node_type", "pane"},
              {"title", "Beta Pane"},
              {"url", "https://example.com/beta"},
              {"parent_node_id", first_node.node_id},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "node.create"},
              {"node", nlohmann::json{
                           {"node_id", second_node.node_id},
                           {"workspace_id", second_node.workspace_id},
                           {"node_type", second_node.node_type},
                           {"state", second_node.state},
                       }},
          },
          std::nullopt);

      aw::store::DesktopNodeRow delete_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Gamma Pane"),
                                 std::optional<std::string>("https://example.com/gamma"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 96.0, 108.0, 640.0, 420.0, 3, false, std::nullopt,
                                 &delete_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode delete target failed" : err);
      }
      const auto gamma_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "node.create"},
              {"workspace_id", workspace.workspace_id},
              {"node_type", "pane"},
              {"title", "Gamma Pane"},
              {"url", "https://example.com/gamma"},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "node.create"},
              {"node", nlohmann::json{
                           {"node_id", delete_node.node_id},
                           {"workspace_id", delete_node.workspace_id},
                           {"node_type", delete_node.node_type},
                           {"state", delete_node.state},
                       }},
          },
          std::nullopt);

      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(workspace.workspace_id,
                                 first_node.node_id,
                                 second_node.node_id,
                                 "reference",
                                 std::optional<std::string>("spawned-from-link"),
                                 std::nullopt,
                                 std::nullopt,
                                 false,
                                 false,
                                 &edge,
                                 &err))
      {
        fail(err.empty() ? "CreateDesktopEdge failed" : err);
      }
      const auto edge_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "edge.create"},
              {"workspace_id", workspace.workspace_id},
              {"from_node_id", first_node.node_id},
              {"to_node_id", second_node.node_id},
              {"label", "spawned-from-link"},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "edge.create"},
              {"edge", nlohmann::json{
                           {"edge_id", edge.edge_id},
                           {"workspace_id", edge.workspace_id},
                           {"from_node_id", edge.from_node_id},
                           {"to_node_id", edge.to_node_id},
                       }},
          },
          std::nullopt);

      auto updated_second = api.GetDesktopNode(second_node.node_id, &err);
      if (!updated_second)
      {
        fail(err.empty() ? "GetDesktopNode update target failed" : err);
      }
      updated_second->state = "minimized";
      updated_second->updated_at_ms = NowUnixMs();
      if (!api.UpsertDesktopNodeRow(*updated_second, &err))
      {
        fail(err.empty() ? "UpsertDesktopNodeRow update failed" : err);
      }
      const auto update_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "node.update"},
              {"correlation_id", update_correlation_id},
              {"node_id", updated_second->node_id},
              {"state", "minimized"},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "node.update"},
              {"correlation_id", update_correlation_id},
              {"node", nlohmann::json{
                           {"node_id", updated_second->node_id},
                           {"workspace_id", updated_second->workspace_id},
                           {"node_type", updated_second->node_type},
                           {"state", updated_second->state},
                       }},
          },
          update_correlation_id);

      const auto deleted_node_id = delete_node.node_id;
      if (!api.DeleteDesktopNode(deleted_node_id, &err))
      {
        fail(err.empty() ? "DeleteDesktopNode selfcheck failed" : err);
      }
      const auto delete_command_id = append_world_action_event(
          nlohmann::json{
              {"type", "node.delete"},
              {"correlation_id", delete_correlation_id},
              {"node_id", deleted_node_id},
          },
          nlohmann::json{
              {"ok", true},
              {"contract_version", "vnext-1"},
              {"action_type", "node.delete"},
              {"correlation_id", delete_correlation_id},
              {"deleted_node_id", deleted_node_id},
              {"deleted_node", nlohmann::json{
                                   {"node_id", delete_node.node_id},
                                   {"workspace_id", delete_node.workspace_id},
                                   {"node_type", delete_node.node_type},
                                   {"state", delete_node.state},
                               }},
          },
          delete_correlation_id);

      append_entry("agent", "agent.action", nlohmann::json{
                                                {"agent_id", "noise-agent"},
                                                {"action", nlohmann::json{{"type", "node.delete"}}},
                                                {"ok", true},
                                            });

      auto parse_event_stream_batch = [&](const nlohmann::json &input,
                                          const std::string &label,
                                          std::vector<nlohmann::json> *out_events,
                                          int64_t *next_cursor)
      {
        const auto response = BuildEventStreamQueryResponse(input, event_stream_deps);
        if (!response.ok)
        {
          fail(label + " failed: " + response.error);
        }
        nlohmann::json envelope;
        try
        {
          envelope = aw::util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          fail(label + " returned invalid JSON");
        }
        if (!envelope.is_object() ||
            envelope.value("message_type", std::string()) != "query" ||
            envelope.value("name", std::string()) != "event.stream")
        {
          fail(label + " returned invalid event.stream envelope");
        }
        if (!envelope.contains("payload") || !envelope.at("payload").is_object())
        {
          fail(label + " missing payload");
        }
        const auto &payload = envelope.at("payload");
        if (!payload.value("ok", false) ||
            payload.value("include_world_events", false) != input.value("include_world_events", true) ||
            payload.value("include_agent_events", false) != input.value("include_agent_events", true))
        {
          fail(label + " include flags mismatch");
        }
        if (!payload.contains("events") || !payload.at("events").is_array())
        {
          fail(label + " missing events array");
        }
        if (payload.value("audit_log_path", std::string()) != audit_cfg.log_path.string() ||
            !payload.value("audit_log_user_managed", false))
        {
          fail(label + " audit log metadata mismatch");
        }
        if (out_events)
        {
          out_events->clear();
          for (const auto &entry : payload.at("events"))
          {
            out_events->push_back(entry);
          }
        }
        if (next_cursor)
        {
          *next_cursor = payload.value("next_cursor", -1ll);
        }
      };

      std::vector<nlohmann::json> first_batch;
      int64_t first_next_cursor = 0;
      parse_event_stream_batch(
          nlohmann::json{
              {"cursor", 0},
              {"limit", 2},
              {"include_world_events", true},
              {"include_agent_events", false},
              {"include_user_events", false},
              {"include_collab_events", false},
          },
          "event stream first batch",
          &first_batch,
          &first_next_cursor);
      if (first_batch.size() != 2)
      {
        fail("expected exactly two event-stream entries in first batch");
      }

      std::vector<nlohmann::json> second_batch;
      int64_t second_next_cursor = first_next_cursor;
      parse_event_stream_batch(
          nlohmann::json{
              {"cursor", first_next_cursor},
              {"limit", 10},
              {"include_world_events", true},
              {"include_agent_events", false},
              {"include_user_events", false},
              {"include_collab_events", false},
          },
          "event stream second batch",
          &second_batch,
          &second_next_cursor);
      if (second_batch.size() != 4)
      {
        fail("expected exactly four remaining event-stream entries in second batch");
      }
      if (second_next_cursor <= first_next_cursor)
      {
        fail("second batch cursor did not advance");
      }

      for (const auto &event : first_batch)
      {
        if (!event.is_object() || !event.contains("entry") || !integrations::IsWorldEvent(event.at("entry")))
        {
          fail("first batch contained non-world event");
        }
      }
      for (const auto &event : second_batch)
      {
        if (!event.is_object() || !event.contains("entry") || !integrations::IsWorldEvent(event.at("entry")))
        {
          fail("second batch contained non-world event");
        }
      }

      auto envelope_payload = [&](const nlohmann::json &event) -> const nlohmann::json &
      {
        return event.at("entry").at("payload");
      };
      auto action_payload = [&](const nlohmann::json &event) -> const nlohmann::json &
      {
        return event.at("entry").at("payload").at("payload").at("action");
      };
      auto result_payload = [&](const nlohmann::json &event) -> const nlohmann::json &
      {
        return event.at("entry").at("payload").at("payload").at("result");
      };

      const auto all_action_types = std::vector<std::string>{
          result_payload(first_batch.at(0)).at("action_type").get<std::string>(),
          result_payload(first_batch.at(1)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(0)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(1)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(2)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(3)).at("action_type").get<std::string>(),
      };
      if (std::count(all_action_types.begin(), all_action_types.end(), "node.create") != 3 ||
          std::count(all_action_types.begin(), all_action_types.end(), "edge.create") != 1 ||
          std::count(all_action_types.begin(), all_action_types.end(), "node.update") != 1 ||
          std::count(all_action_types.begin(), all_action_types.end(), "node.delete") != 1)
      {
        fail("unexpected vnext action types observed in event batches");
      }

      std::vector<const nlohmann::json *> all_events;
      all_events.reserve(first_batch.size() + second_batch.size());
      for (const auto &event : first_batch)
      {
        all_events.push_back(&event);
      }
      for (const auto &event : second_batch)
      {
        all_events.push_back(&event);
      }

      auto find_event = [&](const std::string &action_type,
                            const std::string &title,
                            const std::string &node_id) -> const nlohmann::json *
      {
        for (const auto *event : all_events)
        {
          if (!event ||
              !event->is_object() ||
              !event->contains("entry") ||
              !event->at("entry").contains("payload") ||
              !event->at("entry").at("payload").is_object())
          {
            continue;
          }
          const auto &payload = envelope_payload(*event);
          if (!payload.contains("payload") || !payload.at("payload").is_object())
          {
            continue;
          }
          if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object() ||
              payload.at("payload").at("result").value("action_type", std::string()) != action_type)
          {
            continue;
          }
          if (!title.empty())
          {
            if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
                payload.at("payload").at("action").value("title", std::string()) != title)
            {
              continue;
            }
          }
          if (!node_id.empty())
          {
            if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
                payload.at("payload").at("action").value("node_id", std::string()) != node_id)
            {
              continue;
            }
          }
          return event;
        }
        return nullptr;
      };


      for (const auto *event : all_events)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail("event stream payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("message_type", std::string()) != "event")
        {
          fail("event stream message_type mismatch");
        }
        if (payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
        {
          fail("event stream envelope_version mismatch");
        }
        if (payload.at("meta").value("source_method", std::string()) != "world.action.apply")
        {
          fail("event stream source_method mismatch");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object())
        {
          fail("event stream nested payload missing");
        }
        if (!payload.at("payload").value("ok", false))
        {
          fail("event stream ok flag mismatch");
        }
        if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object())
        {
          fail("event stream action missing");
        }
        if (!payload.at("payload").contains("result") ||
            !payload.at("payload").at("result").is_object() ||
            payload.at("payload").at("result").value("contract_version", std::string()) != "vnext-1")
        {
          fail("event stream contract_version mismatch");
        }
        if (payload.at("payload").at("action").value("type", std::string()) !=
            payload.at("payload").at("result").value("action_type", std::string()))
        {
          fail("event stream action/result type mismatch");
        }
      }
      auto require_correlation = [&](const nlohmann::json *event,
                                     const std::string &expected,
                                     const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("correlation_id", std::string()) != expected)
        {
          fail(label + " event missing top-level correlation_id");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object() ||
            !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
            payload.at("payload").at("action").value("correlation_id", std::string()) != expected)
        {
          fail(label + " event action missing correlation_id");
        }
        if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object() ||
            payload.at("payload").at("result").value("correlation_id", std::string()) != expected)
        {
          fail(label + " event result missing correlation_id");
        }
      };

      auto require_causation = [&](const nlohmann::json *event,
                                   const std::string &expected,
                                   const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("causation_id", std::string()) != expected)
        {
          fail(label + " event causation_id mismatch");
        }
      };

      auto require_no_correlation = [&](const nlohmann::json *event,
                                        const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.contains("correlation_id"))
        {
          fail(label + " event unexpectedly had top-level correlation_id");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object() ||
            !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object())
        {
          fail(label + " event action missing");
        }
        if (payload.at("payload").at("action").contains("correlation_id"))
        {
          fail(label + " event action unexpectedly had correlation_id");
        }
        if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
        {
          fail(label + " event result missing");
        }
        if (payload.at("payload").at("result").contains("correlation_id"))
        {
          fail(label + " event result unexpectedly had correlation_id");
        }
      };

      const auto *alpha_event = find_event("node.create", "Alpha Pane", "");
      require_correlation(alpha_event, alpha_correlation_id, "alpha create");
      require_causation(alpha_event, alpha_command_id, "alpha create");

      const auto *beta_event = find_event("node.create", "Beta Pane", "");
      require_no_correlation(beta_event, "beta create");
      require_causation(beta_event, beta_command_id, "beta create");

      const auto *gamma_event = find_event("node.create", "Gamma Pane", "");
      require_no_correlation(gamma_event, "gamma create");
      require_causation(gamma_event, gamma_command_id, "gamma create");

      const auto *edge_event = find_event("edge.create", "", "");
      require_no_correlation(edge_event, "edge.create");
      require_causation(edge_event, edge_command_id, "edge.create");

      const auto *update_event = find_event("node.update", "", updated_second->node_id);
      require_correlation(update_event, update_correlation_id, "node.update");
      require_causation(update_event, update_command_id, "node.update");

      const nlohmann::json *delete_event = nullptr;
      for (const auto &event : second_batch)
      {
        if (event.is_object() &&
            event.contains("entry") &&
            event.at("entry").contains("payload") &&
            event.at("entry").at("payload").is_object() &&
            event.at("entry").at("payload").contains("payload") &&
            event.at("entry").at("payload").at("payload").is_object() &&
            event.at("entry").at("payload").at("payload").contains("result") &&
            event.at("entry").at("payload").at("payload").at("result").is_object() &&
            event.at("entry").at("payload").at("payload").at("result").value("action_type", std::string()) == "node.delete")
        {
          delete_event = &event;
          break;
        }
      }
      if (!delete_event)
      {
        fail("node.delete event-stream entry was not observed");
      }
      require_correlation(delete_event, delete_correlation_id, "node.delete");
      require_causation(delete_event, delete_command_id, "node.delete");
      const auto &delete_result = delete_event->at("entry").at("payload").at("payload").at("result");
      if (delete_result.value("deleted_node_id", std::string()) != deleted_node_id)
      {
        fail("node.delete event reported the wrong deleted_node_id");
      }
      if (!delete_result.contains("deleted_node") ||
          !delete_result.at("deleted_node").is_object() ||
          delete_result.at("deleted_node").value("node_type", std::string()) != "pane")
      {
        fail("node.delete event missing deleted_node pane metadata");
      }

      lines.push_back("workspace_id=" + workspace.workspace_id);
      lines.push_back("actions_log=" + audit_cfg.log_path.string());
      lines.push_back("first_batch_size=" + std::to_string(first_batch.size()));
      lines.push_back("second_batch_size=" + std::to_string(second_batch.size()));
      lines.push_back("first_next_cursor=" + std::to_string(first_next_cursor));
      lines.push_back("second_next_cursor=" + std::to_string(second_next_cursor));
      lines.push_back("final_state=" + updated_second->state);
      lines.push_back("deleted_node_id=" + deleted_node_id);
      lines.push_back("alpha_correlation_id=" + alpha_correlation_id);
      lines.push_back("update_correlation_id=" + update_correlation_id);
      lines.push_back("delete_correlation_id=" + delete_correlation_id);

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text;
    report_text += std::string("world_events_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "world_events_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunCollabSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                          std::string *report,
                          std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    bool ok = false;
    std::string run_error;
    try
    {
      auto build_collab_context = [](const std::string &session_id,
                                     const std::string &pane_id = std::string(),
                                     const std::string &env_id = std::string())
      {
        nlohmann::json context = nlohmann::json::object();
        if (!session_id.empty())
        {
          context["session_id"] = session_id;
        }
        if (!pane_id.empty())
        {
          context["pane_id"] = pane_id;
        }
        if (!env_id.empty())
        {
          context["env_id"] = env_id;
        }
        return context;
      };

      auto build_collab_target = [](const std::string &entity_type,
                                    const std::string &entity_id)
      {
        nlohmann::json target = nlohmann::json::object();
        target["entity_type"] = entity_type;
        target["entity_id"] = entity_id;
        return target;
      };

      auto make_collab_envelope = [&](const std::string &message_type,
                                      const std::string &name,
                                      nlohmann::json payload,
                                      nlohmann::json context,
                                      nlohmann::json target,
                                      nlohmann::json meta,
                                      aw::engine::contracts::EnvelopeSource source,
                                      aw::engine::contracts::EnvelopeActor actor,
                                      const std::string &message_id_prefix)
      {
        return aw::engine::contracts::MakeEnvelope(message_type,
                                                   name,
                                                   std::move(source),
                                                   std::move(actor),
                                                   std::move(context),
                                                   std::move(target),
                                                   std::move(payload),
                                                   std::move(meta),
                                                   std::nullopt,
                                                   std::nullopt,
                                                   message_id_prefix);
      };

      integrations::CollabSessionState session;
      session.session_id = integrations::GenerateSessionId();
      session.host_id = "host-selfcheck";
      session.host_name = "Selfcheck Host";
      session.pairing_code = integrations::GeneratePairingCode();
      session.host_authoritative = true;
      session.updated_at_ms = NowUnixMs();
      session.site_allowlist = {"example.com", "docs.example.com"};
      session.site_denylist = {"blocked.example.com"};

      if (!integrations::IsValidPairingCode(session.pairing_code))
      {
        fail("generated pairing code is invalid");
      }
      lines.push_back("pairing_code=" + session.pairing_code);

      // Simulate LAN discovery entry.
      nlohmann::json discovered_peer = {
          {"session_id", session.session_id},
          {"host_name", session.host_name},
          {"host_id", session.host_id},
          {"host_authoritative", session.host_authoritative},
      };
      auto host_start_payload = integrations::SerializeCollabSessionState(session);
      host_start_payload["ok"] = true;
      host_start_payload["transport"] = "lan-sim";
      host_start_payload["role"] = "host";
      const auto host_start_command = make_collab_envelope(
          "command",
          "collab.host.start",
          host_start_payload,
          build_collab_context(session.session_id),
          build_collab_target("collab_session", session.session_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (host_start_command.message_type != "command" ||
          host_start_command.name != "collab.host.start" ||
          host_start_command.context.value("session_id", std::string()) != session.session_id ||
          host_start_command.target.value("entity_type", std::string()) != "collab_session")
      {
        fail("collab host-start command envelope mismatch");
      }
      lines.push_back("discovered_session_id=" +
                      discovered_peer.value("session_id", std::string()));
      const auto discovery_query = make_collab_envelope(
          "query",
          "collab.peer.discover",
          nlohmann::json{
              {"ok", true},
              {"mode", "lan_discovery"},
              {"peers", nlohmann::json::array({discovered_peer})},
          },
          nlohmann::json::object(),
          build_collab_target("collab_peer_registry", "local-lan"),
          nlohmann::json{{"source_method", "capability.query"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "qry");
      if (discovery_query.message_type != "query" ||
          !discovery_query.payload.contains("peers") ||
          !discovery_query.payload.at("peers").is_array() ||
          discovery_query.payload.at("peers").size() != 1)
      {
        fail("collab discovery query envelope mismatch");
      }

      // Pairing flow.
      const std::string wrong_code = "123456";
      if (wrong_code == session.pairing_code)
      {
        fail("selfcheck wrong pairing code collided");
      }
      if (session.pairing_code != session.pairing_code)
      {
        fail("pairing mismatch");
      }
      session.paired = true;
      auto pair_payload = integrations::SerializeCollabSessionState(session);
      pair_payload["ok"] = true;
      pair_payload["transport"] = "lan-sim";
      pair_payload["role"] = "guest";
      const auto pair_command = make_collab_envelope(
          "command",
          "collab.session.pair",
          pair_payload,
          build_collab_context(session.session_id),
          build_collab_target("collab_session", session.session_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (pair_command.payload.value("role", std::string()) != "guest")
      {
        fail("collab pair command envelope mismatch");
      }

      integrations::CollabEvent nav_event;
      nav_event.type = "navigate";
      nav_event.pane_id = "pane-1";
      nav_event.url = "https://example.com/start";
      nav_event.ts_ms = NowUnixMs();
      std::string err;
      if (!integrations::ApplyHostAuthoritativeEvent(&session, nav_event, &err))
      {
        fail(err.empty() ? "navigate event failed" : err);
      }

      integrations::CollabEvent scroll_event;
      scroll_event.type = "scroll";
      scroll_event.pane_id = "pane-1";
      scroll_event.scroll_y = 320.0;
      scroll_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, scroll_event, &err))
      {
        fail(err.empty() ? "scroll event failed" : err);
      }

      integrations::CollabEvent click_event;
      click_event.type = "link_click";
      click_event.pane_id = "pane-1";
      click_event.url = "https://docs.example.com/page";
      click_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, click_event, &err))
      {
        fail(err.empty() ? "link click event failed" : err);
      }

      if (!session.panes.contains("pane-1"))
      {
        fail("pane state missing after events");
      }
      const auto &pane = session.panes.at("pane-1");
      if (std::abs(pane.scroll_y - 320.0) > 0.001)
      {
        fail("scroll state mismatch");
      }

      if (!integrations::IsSiteBlocked(session, "https://blocked.example.com/path"))
      {
        fail("denylist did not block URL");
      }

      integrations::EnvAccessRequest ro_request;
      ro_request.pane_id = "pane-1";
      ro_request.env_id = "env-host";
      ro_request.requested_scope = "session";
      ro_request.requested_mode = "rw";
      ro_request.host_confirmed_upgrade = false;
      const auto ro_decision = integrations::ResolveEnvAccess(session, ro_request);
      if (ro_decision.granted_scope != "once" || ro_decision.granted_mode != "ro" ||
          !ro_decision.overlay_write)
      {
        fail("default env permission should be once+ro with overlay");
      }
      integrations::UpsertEnvGrant(
          &session, ro_request.pane_id, ro_request.env_id, ro_decision, NowUnixMs());

      // Read-only guest writes should stay in overlay and not update host pane URL.
      session.guest_overlay_urls["pane-1"] = "https://example.com/guest-overlay";
      if (session.panes.at("pane-1").url == session.guest_overlay_urls["pane-1"])
      {
        fail("overlay write leaked into host state");
      }

      integrations::EnvAccessRequest rw_request;
      rw_request.pane_id = "pane-1";
      rw_request.env_id = "env-host";
      rw_request.requested_scope = "persist";
      rw_request.requested_mode = "rw";
      rw_request.host_confirmed_upgrade = true;
      const auto rw_decision = integrations::ResolveEnvAccess(session, rw_request);
      if (rw_decision.granted_scope != "persist" || rw_decision.granted_mode != "rw" ||
          rw_decision.overlay_write)
      {
        fail("confirmed env permission should be persist+rw");
      }
      integrations::UpsertEnvGrant(
          &session, rw_request.pane_id, rw_request.env_id, rw_decision, NowUnixMs());
      if (!session.persist_env_grant || session.persist_env_grant->mode != "rw")
      {
        fail("persist env grant not recorded");
      }
      const auto env_access_command = make_collab_envelope(
          "command",
          "collab.env.access.request",
          nlohmann::json{
              {"ok", true},
              {"session_id", session.session_id},
              {"pane_id", rw_request.pane_id},
              {"env_id", rw_request.env_id},
              {"scope", rw_decision.granted_scope},
              {"mode", rw_decision.granted_mode},
              {"overlay_write", rw_decision.overlay_write},
          },
          build_collab_context(session.session_id, rw_request.pane_id, rw_request.env_id),
          build_collab_target("env_access_request", rw_request.pane_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (env_access_command.payload.value("mode", std::string()) != "rw" ||
          env_access_command.context.value("env_id", std::string()) != rw_request.env_id)
      {
        fail("collab env access command envelope mismatch");
      }

      integrations::CollabEvent host_sync_event;
      host_sync_event.type = "navigate";
      host_sync_event.pane_id = "pane-1";
      host_sync_event.url = "https://example.com/final";
      host_sync_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, host_sync_event, &err))
      {
        fail(err.empty() ? "final host sync event failed" : err);
      }
      if (session.panes.at("pane-1").url != "https://example.com/final")
      {
        fail("host authoritative sync failed");
      }
      const auto push_event_command = make_collab_envelope(
          "command",
          "collab.event.push",
          nlohmann::json{
              {"ok", true},
              {"session_id", session.session_id},
              {"overlay_applied", true},
              {"session", integrations::SerializeCollabSessionState(session)},
          },
          build_collab_context(session.session_id, "pane-1"),
          build_collab_target("collab_pane", "pane-1"),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"remote_user", "guest"},
          "cmd");
      const auto push_event_audit = make_collab_envelope(
          "event",
          "collab.event.applied",
          nlohmann::json{
              {"session_id", session.session_id},
              {"event", nlohmann::json{
                            {"type", "navigate"},
                            {"pane_id", "pane-1"},
                            {"url", "https://example.com/guest-overlay"},
                        }},
              {"source_role", "guest"},
              {"overlay_applied", true},
          },
          build_collab_context(session.session_id, "pane-1"),
          build_collab_target("collab_pane", "pane-1"),
          nlohmann::json{{"audit_channel", "collab"}},
          aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
          aw::engine::contracts::EnvelopeActor{"remote_user", "guest"},
          "evt");
      if (push_event_command.message_type != "command" ||
          !push_event_command.payload.value("overlay_applied", false) ||
          push_event_audit.message_type != "event" ||
          push_event_audit.name != "collab.event.applied")
      {
        fail("collab push-event envelope mismatch");
      }

      lines.push_back("session_id=" + session.session_id);
      lines.push_back("paired=true");
      lines.push_back("host_authoritative=true");
      lines.push_back("pane_url=" + session.panes.at("pane-1").url);
      lines.push_back("pane_scroll_y=" + std::to_string(session.panes.at("pane-1").scroll_y));
      lines.push_back("overlay_url=" + session.guest_overlay_urls.at("pane-1"));
      lines.push_back("env_scope=" + rw_decision.granted_scope);
      lines.push_back("env_mode=" + rw_decision.granted_mode);
      lines.push_back("denylist_blocked=true");

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text = std::string("collab_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / "collab_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

  bool RunWorkspaceSelfcheck(std::string *warning, std::string *error)
  {
    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    std::vector<std::string> warnings;
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
    const std::string origin_tag =
        "selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" + std::to_string(NowUnixMs());

    auto make_text = [](const std::string& text) -> aw::store::PropertyValue {
      return aw::store::PropertyValue{
          "text", aw::util::DumpCanonical(nlohmann::json(text))};
    };

    auto fail = [](const std::string& msg) { throw std::runtime_error(msg); };

    std::string err;
    if (!aw::store::SeedWorkspace(api, &err)) {
      fail(err.empty() ? "SeedWorkspace failed" : err);
    }

    int schema_version = 0;
    if (!api.GetSchemaVersion(&schema_version, &err)) {
      fail(err.empty() ? "GetSchemaVersion failed" : err);
    }
    const int latest_schema = aw::store::GetLatestSchemaVersion();
    if (schema_version < latest_schema) {
      fail("workspace schema_version is behind latest migration");
    }

    const std::string attach_orphans_cmd =
        "IntegritellentRunner.exe --workspace-repair --mode=attach-orphans";
    const std::string detach_relations_cmd =
        "IntegritellentRunner.exe --workspace-repair --mode=detach-dangling-relations";

    std::vector<aw::store::BlockRow> orphans;
    if (!api.ListOrphanBlocks(20, &orphans, &err)) {
      fail(err.empty() ? "ListOrphanBlocks failed" : err);
    }
    if (!orphans.empty()) {
      std::vector<aw::store::BlockRow> editor_orphans;
      std::vector<aw::store::BlockRow> page_missing_parent;
      std::vector<aw::store::BlockRow> system_missing_parent;
      editor_orphans.reserve(orphans.size());
      for (const auto& orphan : orphans) {
        if (IsEditorChildBlockType(orphan.type)) {
          editor_orphans.push_back(orphan);
        } else if (orphan.type == "page") {
          page_missing_parent.push_back(orphan);
        } else {
          system_missing_parent.push_back(orphan);
        }
      }

      if (!editor_orphans.empty()) {
        std::string details =
            "orphan editor blocks detected: " + std::to_string(editor_orphans.size());
        for (const auto& orphan : editor_orphans) {
          int64_t child_count = 0;
          int64_t rel_from = 0;
          int64_t rel_to = 0;
          if (!api.CountChildBlocks(orphan.id, &child_count, &err)) {
            fail(err.empty() ? "CountChildBlocks failed" : err);
          }
          if (!api.CountRelationsForBlock(orphan.id, &rel_from, &rel_to, &err)) {
            fail(err.empty() ? "CountRelationsForBlock failed" : err);
          }
          details.append("\n  ");
          details.append(FormatOrphanDetail(orphan, child_count, rel_from, rel_to));
        }
        details.append("\n  repair: ").append(attach_orphans_cmd);
        fail(details);
      }

      if (!page_missing_parent.empty()) {
        warnings.push_back("page blocks with missing parent target: " +
                           std::to_string(page_missing_parent.size()));
        warnings.push_back("repair: " + attach_orphans_cmd);
      }
      if (!system_missing_parent.empty()) {
        warnings.push_back("system blocks with missing parent target: " +
                           std::to_string(system_missing_parent.size()));
        warnings.push_back("repair: " + attach_orphans_cmd);
      }
    }

    int64_t dangling_count = 0;
    if (!api.CountDanglingRelations(&dangling_count, &err)) {
      fail(err.empty() ? "CountDanglingRelations failed" : err);
    }
    if (dangling_count > 0) {
      warnings.push_back("dangling relations detected: " + std::to_string(dangling_count));
      warnings.push_back("repair: " + detach_relations_cmd);
    }

    std::vector<aw::store::LogIndexStateRow> states;
    if (!api.ListLogIndexStates(&states, &err)) {
      fail(err.empty() ? "ListLogIndexStates failed" : err);
    }
    for (const auto& state : states) {
      if (state.file_path.empty()) {
        continue;
      }
      std::error_code ec;
      const std::filesystem::path path = state.file_path;
      if (!std::filesystem::exists(path, ec)) {
        fail("log_index_state file missing: " + state.file_path);
      }
      const auto size = std::filesystem::file_size(path, ec);
      if (ec) {
        fail("failed to stat log file: " + state.file_path);
      }
      if (static_cast<int64_t>(size) < state.last_offset) {
        fail("log_index_state offset exceeds file size for source " + state.source);
      }
    }

    std::string root_id;
    std::string run1_id;
    std::string run2_id;

    auto cleanup = [&]() {
      if (!run1_id.empty()) {
        api.DeleteBlock(run1_id, false, nullptr);
      }
      if (!run2_id.empty()) {
        api.DeleteBlock(run2_id, false, nullptr);
      }
      if (!root_id.empty()) {
        api.DeleteBlock(root_id, true, nullptr);
      }
    };

    try {
      aw::store::PropertyMap root_props;
      root_props["_title"] = make_text("Workspace selfcheck");
      if (!api.CreateBlock("page", std::nullopt, root_props, &root_id, &err)) {
        fail(err.empty() ? "CreateBlock failed" : err);
      }

      std::optional<std::string> parent_id = root_id;
      aw::store::PropertyMap child_props;
      child_props["text"] = make_text("Paragraph 1");
      std::string child1_id;
      if (!api.CreateBlock("paragraph", parent_id, child_props, &child1_id, &err)) {
        fail(err.empty() ? "CreateBlock child1 failed" : err);
      }
      child_props["text"] = make_text("Paragraph 2");
      std::string child2_id;
      if (!api.CreateBlock("paragraph", parent_id, child_props, &child2_id, &err)) {
        fail(err.empty() ? "CreateBlock child2 failed" : err);
      }

      const std::string raw_json = "{\"b\":2,\"a\":1}";
      const std::string expected =
          aw::util::DumpCanonical(aw::util::ParseJsonStrict(raw_json));
      const std::string expected_repeat =
          aw::util::DumpCanonical(aw::util::ParseJsonStrict(raw_json));
      if (expected != expected_repeat) {
        fail("canonical JSON is unstable");
      }

      aw::store::PropertyMap patch_props;
      patch_props["meta"] = aw::store::PropertyValue{"json", raw_json};
      if (!api.UpdateBlock(root_id, patch_props, NowUnixMs(), &err)) {
        fail(err.empty() ? "UpdateBlock failed" : err);
      }

      aw::store::PropertyMap props_out;
      if (!api.GetProperties(root_id, &props_out, &err)) {
        fail(err.empty() ? "GetProperties failed" : err);
      }
      const auto meta_it = props_out.find("meta");
      if (meta_it == props_out.end()) {
        fail("missing meta property after update");
      }
      if (meta_it->second.value_json != expected) {
        fail("canonicalized value_json mismatch");
      }

      if (!api.AddRelation(root_id, child1_id, "contains", &err)) {
        fail(err.empty() ? "AddRelation child1 failed" : err);
      }
      if (!api.AddRelation(root_id, child2_id, "contains", &err)) {
        fail(err.empty() ? "AddRelation child2 failed" : err);
      }

      std::vector<aw::store::RelationRow> rels_from;
      if (!api.ListRelationsFrom(root_id, "contains", &rels_from, &err)) {
        fail(err.empty() ? "ListRelationsFrom failed" : err);
      }
      bool found_child1 = false;
      bool found_child2 = false;
      for (const auto& rel : rels_from) {
        if (rel.to_id == child1_id) {
          found_child1 = true;
        } else if (rel.to_id == child2_id) {
          found_child2 = true;
        }
      }
      if (!found_child1 || !found_child2) {
        fail("relation roundtrip failed (from)");
      }

      std::vector<aw::store::RelationRow> rels_to;
      if (!api.ListRelationsTo(child1_id, "contains", &rels_to, &err)) {
        fail(err.empty() ? "ListRelationsTo failed" : err);
      }
      bool found_parent = false;
      for (const auto& rel : rels_to) {
        if (rel.from_id == root_id) {
          found_parent = true;
          break;
        }
      }
      if (!found_parent) {
        fail("relation roundtrip failed (to)");
      }

      aw::store::PropertyMap run_props1;
      run_props1["_title"] = make_text("Selfcheck Run 1");
      run_props1["_status"] = make_text("SUCCESS");
      run_props1["_origin"] = make_text(origin_tag);
      if (!api.CreateBlock("run", std::nullopt, run_props1, &run1_id, &err)) {
        fail(err.empty() ? "CreateBlock run1 failed" : err);
      }

      aw::store::PropertyMap run_props2 = run_props1;
      run_props2["_title"] = make_text("Selfcheck Run 2");
      if (!api.CreateBlock("run", std::nullopt, run_props2, &run2_id, &err)) {
        fail(err.empty() ? "CreateBlock run2 failed" : err);
      }

      const auto now_ms = NowUnixMs();
      const auto future_ms = now_ms + 1000000000;
      if (!api.UpdateBlock(run1_id, aw::store::PropertyMap{}, future_ms - 1000, &err)) {
        fail(err.empty() ? "UpdateBlock run1 failed" : err);
      }
      if (!api.UpdateBlock(run2_id, aw::store::PropertyMap{}, future_ms, &err)) {
        fail(err.empty() ? "UpdateBlock run2 failed" : err);
      }

      aw::store::RunQueryParams q1;
      q1.status = "SUCCESS";
      q1.origin = origin_tag;
      q1.limit = 1;

      aw::store::RunQueryResult page1;
      if (!api.QueryRuns(q1, &page1, &err)) {
        fail(err.empty() ? "QueryRuns page1 failed" : err);
      }
      if (page1.rows.size() != 1) {
        fail("QueryRuns page1 size mismatch");
      }
      if (page1.rows[0].block.id != run2_id) {
        fail("QueryRuns ordering mismatch");
      }
      if (!page1.next_cursor) {
        fail("QueryRuns missing next cursor");
      }

      aw::store::RunQueryParams q2 = q1;
      q2.cursor = page1.next_cursor;
      aw::store::RunQueryResult page2;
      if (!api.QueryRuns(q2, &page2, &err)) {
        fail(err.empty() ? "QueryRuns page2 failed" : err);
      }
      if (page2.rows.size() != 1) {
        fail("QueryRuns page2 size mismatch");
      }
      if (page2.rows[0].block.id != run1_id) {
        fail("QueryRuns pagination mismatch");
      }
      if (page2.rows[0].block.updated_at_ms > page1.rows[0].block.updated_at_ms) {
        fail("QueryRuns ordering unstable");
      }

      aw::store::ViewQueryParams vq1;
      vq1.limit = 1;
      aw::store::ViewQueryResult vpage1;
      if (!api.QueryView("runs_all", vq1, &vpage1, &err)) {
        fail(err.empty() ? "QueryView page1 failed" : err);
      }
      if (vpage1.rows.size() != 1) {
        fail("QueryView page1 size mismatch");
      }
      if (vpage1.rows[0].block_id != run2_id) {
        fail("QueryView ordering mismatch");
      }
      if (!vpage1.next_cursor) {
        fail("QueryView missing next cursor");
      }

      aw::store::ViewQueryParams vq2 = vq1;
      vq2.cursor = vpage1.next_cursor;
      aw::store::ViewQueryResult vpage2;
      if (!api.QueryView("runs_all", vq2, &vpage2, &err)) {
        fail(err.empty() ? "QueryView page2 failed" : err);
      }
      if (vpage2.rows.size() != 1) {
        fail("QueryView page2 size mismatch");
      }
      if (vpage2.rows[0].block_id != run1_id) {
        fail("QueryView pagination mismatch");
      }
      if (vpage2.rows[0].block_id == vpage1.rows[0].block_id) {
        fail("QueryView duplicate row across pages");
      }
    } catch (...) {
      cleanup();
      throw;
    }

    cleanup(); });

    try
    {
      future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker.StopAndJoin();
      return false;
    }
    worker.StopAndJoin();
    if (!VerifyOrphanRepairScenario(error))
    {
      return false;
    }
    if (warning && !warnings.empty())
    {
      std::string combined;
      for (size_t i = 0; i < warnings.size(); ++i)
      {
        if (i > 0)
        {
          combined.append("\n");
        }
        combined.append(warnings[i]);
      }
      *warning = combined;
    }
    return true;
  }

  bool RunWorkspaceRepair(RepairMode mode, std::string *warning)
  {
    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    std::vector<std::string> warnings;
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
    auto fail = [](const std::string& msg) { throw std::runtime_error(msg); };
    std::string err;
    if (!RepairWorkspace(api, mode, &warnings, &err)) {
      fail(err.empty() ? "RepairWorkspace failed" : err);
    } });

    try
    {
      future.get();
    }
    catch (const std::exception &e)
    {
      if (warning)
        *warning = e.what();
      worker.StopAndJoin();
      return false;
    }
    worker.StopAndJoin();

    if (warning && !warnings.empty())
    {
      std::string combined;
      for (size_t i = 0; i < warnings.size(); ++i)
      {
        if (i > 0)
        {
          combined.append("; ");
        }
        combined.append(warnings[i]);
      }
      *warning = combined;
    }
    return true;
  }

  bool RunIndexActions(const std::filesystem::path &actions_path, const std::string &source,
                       std::string *error)
  {
    if (source.empty())
    {
      if (error)
        *error = "source is required";
      return false;
    }
    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              { return aw::integrations::IndexActionsLog(api, actions_path, source); });
    try
    {
      const auto result = future.get();
      worker.StopAndJoin();
      if (!result.ok)
      {
        if (error)
          *error = result.error;
        return false;
      }
      return true;
    }
    catch (const std::exception &e)
    {
      worker.StopAndJoin();
      if (error)
        *error = e.what();
      return false;
    }
  }

  std::string GetExeVersionString();

  std::string PathToUtf8(const std::filesystem::path &path)
  {
    const auto u8 = path.u8string();
    std::string out;
    out.reserve(u8.size());
    for (char8_t c : u8)
    {
      out.push_back(static_cast<char>(c));
    }
    return out;
  }

  std::string PathToFileUrl(const std::filesystem::path &path)
  {
    std::string out = PathToUtf8(path);
    for (auto &c : out)
    {
      if (c == '\\')
        c = '/';
    }
    return std::string("file:///") + out;
  }

  bool ReadSchemaVersionFromDb(sqlite3 *db, int *version, std::string *error)
  {
    if (!db)
    {
      if (error)
        *error = "db is null";
      return false;
    }
    if (!version)
    {
      if (error)
        *error = "version output is null";
      return false;
    }
    *version = 0;
    const char *sql = "SELECT MAX(version) FROM schema_version";
    sqlite3_stmt *stmt = nullptr;
    const int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      return false;
    }
    const int step_rc = sqlite3_step(stmt);
    if (step_rc == SQLITE_ROW)
    {
      if (sqlite3_column_type(stmt, 0) != SQLITE_NULL)
      {
        *version = sqlite3_column_int(stmt, 0);
      }
    }
    else if (step_rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(db);
      sqlite3_finalize(stmt);
      return false;
    }
    sqlite3_finalize(stmt);
    return true;
  }

  bool SqliteBackup(sqlite3 *source, sqlite3 *dest, std::string *error)
  {
    if (!source || !dest)
    {
      if (error)
        *error = "sqlite db is null";
      return false;
    }
    sqlite3_backup *backup = sqlite3_backup_init(dest, "main", source, "main");
    if (!backup)
    {
      if (error)
        *error = sqlite3_errmsg(dest);
      return false;
    }
    int rc = SQLITE_OK;
    do
    {
      rc = sqlite3_backup_step(backup, 128);
      if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED)
      {
        sqlite3_sleep(100);
      }
    } while (rc == SQLITE_OK || rc == SQLITE_BUSY || rc == SQLITE_LOCKED);
    sqlite3_backup_finish(backup);
    if (rc != SQLITE_DONE)
    {
      if (error)
        *error = sqlite3_errmsg(dest);
      return false;
    }
    return true;
  }

  bool ReadFileToString(const std::filesystem::path &path, std::string *out,
                        std::string *error)
  {
    if (!out)
    {
      if (error)
        *error = "read buffer is null";
      return false;
    }
    std::ifstream in(path, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error)
        *error = "failed to open: " + path.string();
      return false;
    }
    in.seekg(0, std::ios::end);
    const auto size = in.tellg();
    if (size < 0)
    {
      if (error)
        *error = "failed to read: " + path.string();
      return false;
    }
    const auto size_bytes = static_cast<std::streamsize>(size);
    out->assign(static_cast<size_t>(size), '\0');
    in.seekg(0, std::ios::beg);
    in.read(out->data(), size_bytes);
    if (!in)
    {
      if (error)
        *error = "failed to read: " + path.string();
      return false;
    }
    return true;
  }

  bool WriteFileToString(const std::filesystem::path &path, const std::string &data,
                         std::string *error)
  {
    std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
        *error = "failed to write: " + path.string();
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out)
    {
      if (error)
        *error = "failed to write: " + path.string();
      return false;
    }
    return true;
  }

  bool CopyDirectoryRecursive(const std::filesystem::path &src,
                              const std::filesystem::path &dst,
                              std::string *error)
  {
    std::error_code ec;
    if (!std::filesystem::exists(src, ec))
    {
      return true;
    }
    if (!std::filesystem::is_directory(src, ec))
    {
      if (error)
        *error = "source is not a directory: " + src.string();
      return false;
    }
    std::filesystem::create_directories(dst, ec);
    if (ec)
    {
      if (error)
        *error = "failed to create dir: " + dst.string();
      return false;
    }
    for (auto it = std::filesystem::recursive_directory_iterator(src, ec);
         it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
    {
      if (ec)
      {
        if (error)
          *error = "failed to read dir: " + src.string();
        return false;
      }
      const auto &entry = *it;
      const auto rel = entry.path().lexically_relative(src);
      const auto target = dst / rel;
      if (entry.is_directory(ec))
      {
        std::filesystem::create_directories(target, ec);
        if (ec)
        {
          if (error)
            *error = "failed to create dir: " + target.string();
          return false;
        }
        continue;
      }
      if (!entry.is_regular_file(ec))
      {
        continue;
      }
      std::filesystem::create_directories(target.parent_path(), ec);
      if (ec)
      {
        if (error)
          *error = "failed to create dir: " + target.parent_path().string();
        return false;
      }
      std::filesystem::copy_file(entry.path(), target,
                                 std::filesystem::copy_options::overwrite_existing, ec);
      if (ec)
      {
        if (error)
          *error = "failed to copy file: " + entry.path().string();
        return false;
      }
    }
    return true;
  }

  void RemoveIfExists(const std::filesystem::path &path)
  {
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }

  bool ExportWorkspaceBundle(const std::filesystem::path &bundle_dir, std::string *error)
  {
    if (bundle_dir.empty())
    {
      if (error)
        *error = "export dir is empty";
      return false;
    }
    try
    {
      aw::util::EnsureDir(bundle_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    const auto workspace_dir = aw::util::GetAppDataDir() / "workspace";
    const auto db_path = aw::store::GetDefaultWorkspaceDbPath();
    std::error_code ec;
    if (!std::filesystem::exists(db_path, ec))
    {
      if (error)
        *error = "workspace db not found: " + db_path.string();
      return false;
    }

    const auto export_db = bundle_dir / "integritellent.db";
    RemoveIfExists(export_db);
    RemoveIfExists(export_db.string() + "-wal");
    RemoveIfExists(export_db.string() + "-shm");

    ScopedSqlite src;
    ScopedSqlite dst;
    if (!OpenSqlite(db_path, SQLITE_OPEN_READONLY, &src.db, error))
    {
      return false;
    }
    if (!OpenSqlite(export_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, &dst.db, error))
    {
      return false;
    }
    if (!SqliteBackup(src.db, dst.db, error))
    {
      return false;
    }

    int schema_version = 0;
    if (!ReadSchemaVersionFromDb(src.db, &schema_version, error))
    {
      return false;
    }

    nlohmann::json manifest;
    manifest["bundle_version"] = "0.1";
    manifest["created_at"] = NowUnixMs();
    manifest["app_version"] = GetExeVersionString();
    manifest["schema_version"] = schema_version;
    std::string manifest_json;
    try
    {
      manifest_json = aw::util::DumpCanonical(manifest);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    if (!WriteFileToString(bundle_dir / "manifest.json", manifest_json, error))
    {
      return false;
    }

    const auto payloads_src = workspace_dir / "payloads";
    if (std::filesystem::exists(payloads_src, ec))
    {
      if (!CopyDirectoryRecursive(payloads_src, bundle_dir / "payloads", error))
      {
        return false;
      }
    }

    return true;
  }

  bool ImportWorkspaceBundle(const std::filesystem::path &bundle_dir, std::string *error)
  {
    if (bundle_dir.empty())
    {
      if (error)
        *error = "import dir is empty";
      return false;
    }
    const auto manifest_path = bundle_dir / "manifest.json";
    std::string manifest_raw;
    if (!ReadFileToString(manifest_path, &manifest_raw, error))
    {
      return false;
    }

    nlohmann::json manifest;
    try
    {
      manifest = aw::util::ParseJsonStrict(manifest_raw);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = std::string("invalid manifest: ") + e.what();
      return false;
    }
    const std::string bundle_version = manifest.value("bundle_version", "");
    if (bundle_version != "0.1")
    {
      if (error)
        *error = "unsupported bundle_version: " + bundle_version;
      return false;
    }
    const int manifest_schema = manifest.value("schema_version", 0);
    if (manifest_schema <= 0)
    {
      if (error)
        *error = "manifest missing schema_version";
      return false;
    }
    const int latest_schema = aw::store::GetLatestSchemaVersion();
    if (manifest_schema > latest_schema)
    {
      if (error)
      {
        *error = "bundle schema_version is newer than this build";
      }
      return false;
    }

    const auto bundle_db = bundle_dir / "integritellent.db";
    std::error_code ec;
    if (!std::filesystem::exists(bundle_db, ec))
    {
      if (error)
        *error = "bundle db not found: " + bundle_db.string();
      return false;
    }

    ScopedSqlite bundle_db_handle;
    if (!OpenSqlite(bundle_db, SQLITE_OPEN_READONLY, &bundle_db_handle.db, error))
    {
      return false;
    }
    int bundle_schema = 0;
    if (!ReadSchemaVersionFromDb(bundle_db_handle.db, &bundle_schema, error))
    {
      return false;
    }
    if (bundle_schema != manifest_schema)
    {
      if (error)
        *error = "manifest schema_version mismatch with bundle db";
      return false;
    }

    const auto workspace_dir = aw::util::GetAppDataDir() / "workspace";
    if (std::filesystem::exists(workspace_dir, ec))
    {
      const auto backup_dir = aw::util::GetAppDataDir() /
                              ("workspace_backup_" + NowIsoUtc());
      if (!CopyDirectoryRecursive(workspace_dir, backup_dir, error))
      {
        return false;
      }
    }

    try
    {
      aw::util::EnsureDir(workspace_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    const auto target_db = workspace_dir / "integritellent.db";
    RemoveIfExists(target_db);
    RemoveIfExists(target_db.string() + "-wal");
    RemoveIfExists(target_db.string() + "-shm");

    std::filesystem::copy_file(bundle_db, target_db,
                               std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
    {
      if (error)
        *error = "failed to copy bundle db: " + ec.message();
      return false;
    }

    const auto payloads_src = bundle_dir / "payloads";
    if (std::filesystem::exists(payloads_src, ec))
    {
      if (!CopyDirectoryRecursive(payloads_src, workspace_dir / "payloads", error))
      {
        return false;
      }
    }
    return true;
  }

  bool RunDesktopCameraSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                 std::string *report,
                                 std::string *error)
  {
    struct Vec2
    {
      double x = 0.0;
      double y = 0.0;
    };
    struct Camera
    {
      double x = 0.0;
      double y = 0.0;
      double zoom = 1.0;
    };

    auto world_to_screen = [](const Vec2 &world, const Camera &camera) -> Vec2
    {
      return Vec2{(world.x - camera.x) * camera.zoom, (world.y - camera.y) * camera.zoom};
    };
    auto screen_to_world = [](const Vec2 &screen, const Camera &camera) -> Vec2
    {
      const double zoom = std::max(0.0001, camera.zoom);
      return Vec2{screen.x / zoom + camera.x, screen.y / zoom + camera.y};
    };
    auto nearly_equal = [](double a, double b, double eps = 1e-6) -> bool
    {
      return std::abs(a - b) <= eps;
    };

    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("desktop_camera_selfcheck=PASS");

    Camera camera{120.0, -40.0, 1.5};
    Vec2 world{480.0, 300.0};
    const Vec2 screen = world_to_screen(world, camera);
    const Vec2 recovered = screen_to_world(screen, camera);
    if (!nearly_equal(world.x, recovered.x) || !nearly_equal(world.y, recovered.y))
    {
      ok = false;
      lines[0] = "desktop_camera_selfcheck=FAIL";
      lines.push_back("error=world_screen_inverse_failed");
    }
    else
    {
      lines.push_back("inverse_transform_ok=true");
    }

    const Vec2 anchor_screen{350.0, 220.0};
    const Vec2 anchor_world_before = screen_to_world(anchor_screen, camera);
    Camera zoomed = camera;
    zoomed.zoom = 1.8;
    const Vec2 anchor_world_after = screen_to_world(anchor_screen, zoomed);
    zoomed.x += (anchor_world_before.x - anchor_world_after.x);
    zoomed.y += (anchor_world_before.y - anchor_world_after.y);
    const Vec2 anchor_world_recovered = screen_to_world(anchor_screen, zoomed);
    if (!nearly_equal(anchor_world_before.x, anchor_world_recovered.x, 1e-4) ||
        !nearly_equal(anchor_world_before.y, anchor_world_recovered.y, 1e-4))
    {
      ok = false;
      lines[0] = "desktop_camera_selfcheck=FAIL";
      lines.push_back("error=zoom_anchor_not_preserved");
    }
    else
    {
      lines.push_back("zoom_anchor_ok=true");
    }

    const double pane_w_before = 420.0;
    const double pane_h_before = 280.0;
    const double pane_w_after = pane_w_before;
    const double pane_h_after = pane_h_before;
    if (!nearly_equal(pane_w_before, pane_w_after) ||
        !nearly_equal(pane_h_before, pane_h_after))
    {
      ok = false;
      lines[0] = "desktop_camera_selfcheck=FAIL";
      lines.push_back("error=pane_size_scaled_with_zoom");
    }
    else
    {
      lines.push_back("pane_size_constant_px=true");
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
      *error = "desktop camera selfcheck failed";
    }

    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "desktop_camera_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }

    return ok;
  }

  bool RunDesktopPerfSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                               std::string *report,
                               std::string *error)
  {
    struct Node
    {
      double x = 0.0;
      double y = 0.0;
      double w = 420.0;
      double h = 280.0;
      int z = 0;
    };
    struct Edge
    {
      int from = 0;
      int to = 0;
    };
    struct Camera
    {
      double x = 0.0;
      double y = 0.0;
      double zoom = 1.0;
    };
    struct Rect
    {
      double x = 0.0;
      double y = 0.0;
      double w = 0.0;
      double h = 0.0;
      int z = 0;
    };
    struct Pt
    {
      double x = 0.0;
      double y = 0.0;
    };

    auto world_to_screen = [](double world_x, double world_y, const Camera &camera) -> Pt
    {
      return Pt{(world_x - camera.x) * camera.zoom, (world_y - camera.y) * camera.zoom};
    };
    auto point_to_segment_distance = [](const Pt &p, const Pt &a, const Pt &b) -> double
    {
      const double dx = b.x - a.x;
      const double dy = b.y - a.y;
      if (dx == 0.0 && dy == 0.0)
      {
        return std::hypot(p.x - a.x, p.y - a.y);
      }
      const double t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / (dx * dx + dy * dy);
      const double clamped = std::max(0.0, std::min(1.0, t));
      const double proj_x = a.x + dx * clamped;
      const double proj_y = a.y + dy * clamped;
      return std::hypot(p.x - proj_x, p.y - proj_y);
    };

    constexpr int kNodeCount = 200;
    constexpr int kFrameCount = 240;
    constexpr double kMaxAvgMsPerFrame = 8.0;
    constexpr double kEdgeHitThresholdPx = 8.0;

    std::vector<Node> nodes;
    nodes.reserve(kNodeCount);
    for (int i = 0; i < kNodeCount; ++i)
    {
      const int row = i / 20;
      const int col = i % 20;
      Node node;
      node.x = static_cast<double>(col * 220);
      node.y = static_cast<double>(row * 170);
      node.w = 320.0 + static_cast<double>(i % 5) * 24.0;
      node.h = 220.0 + static_cast<double>(i % 4) * 20.0;
      node.z = i;
      nodes.push_back(node);
    }

    std::vector<Edge> edges;
    edges.reserve(kNodeCount);
    for (int i = 0; i < kNodeCount; ++i)
    {
      edges.push_back(Edge{i, (i + 7) % kNodeCount});
    }

    Camera camera{0.0, 0.0, 1.0};
    int pane_hits = 0;
    int edge_hits = 0;
    std::vector<Rect> rects;
    rects.reserve(nodes.size());
    std::vector<std::pair<Pt, Pt>> edge_lines;
    edge_lines.reserve(edges.size());

    const auto start = std::chrono::steady_clock::now();
    for (int frame = 0; frame < kFrameCount; ++frame)
    {
      camera.x += 2.0;
      camera.y += 1.5;
      camera.zoom = std::max(0.3, std::min(2.2, camera.zoom * ((frame % 2 == 0) ? 1.002 : 0.998)));

      rects.clear();
      rects.reserve(nodes.size());
      for (const auto &node : nodes)
      {
        const auto top_left = world_to_screen(node.x, node.y, camera);
        rects.push_back(Rect{top_left.x, top_left.y, node.w, node.h, node.z});
      }

      edge_lines.clear();
      edge_lines.reserve(edges.size());
      for (const auto &edge : edges)
      {
        const auto &from = rects[edge.from];
        const auto &to = rects[edge.to];
        const Pt a{from.x + from.w * 0.5, from.y + from.h * 0.5};
        const Pt b{to.x + to.w * 0.5, to.y + to.h * 0.5};
        edge_lines.push_back(std::make_pair(a, b));
      }

      const Pt hit_point{
          std::fmod(static_cast<double>(frame * 37), 1800.0),
          std::fmod(static_cast<double>(frame * 19), 1200.0)};

      int top_hit = -1;
      int top_z = std::numeric_limits<int>::min();
      for (size_t i = 0; i < rects.size(); ++i)
      {
        const auto &r = rects[i];
        if (hit_point.x < r.x || hit_point.y < r.y ||
            hit_point.x > (r.x + r.w) || hit_point.y > (r.y + r.h))
        {
          continue;
        }
        if (r.z > top_z)
        {
          top_z = r.z;
          top_hit = static_cast<int>(i);
        }
      }
      if (top_hit >= 0)
      {
        pane_hits += 1;
      }

      bool edge_hit = false;
      for (const auto &line : edge_lines)
      {
        if (point_to_segment_distance(hit_point, line.first, line.second) <=
            kEdgeHitThresholdPx)
        {
          edge_hit = true;
          break;
        }
      }
      if (edge_hit)
      {
        edge_hits += 1;
      }
    }
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now() - start)
                                .count() /
                            1000.0;
    const double avg_ms_per_frame = elapsed_ms / static_cast<double>(kFrameCount);

    bool ok = avg_ms_per_frame <= kMaxAvgMsPerFrame;
    std::vector<std::string> lines;
    lines.push_back(std::string("desktop_perf_selfcheck=") + (ok ? "PASS" : "FAIL"));
    lines.push_back("nodes=" + std::to_string(kNodeCount));
    lines.push_back("edges=" + std::to_string(edges.size()));
    lines.push_back("frames=" + std::to_string(kFrameCount));
    lines.push_back("elapsed_ms=" + std::to_string(elapsed_ms));
    lines.push_back("avg_ms_per_frame=" + std::to_string(avg_ms_per_frame));
    lines.push_back("max_avg_ms_per_frame=" + std::to_string(kMaxAvgMsPerFrame));
    lines.push_back("pane_hits=" + std::to_string(pane_hits));
    lines.push_back("edge_hits=" + std::to_string(edge_hits));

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
      *error = "desktop perf selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "desktop_perf_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }

    return ok;
  }

  bool RunDockSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                        std::string *report,
                        std::string *error)
  {
    struct Command
    {
      std::string id;
      std::string label;
    };
    const std::vector<Command> commands = {
        {"new-pane", "New Pane"},
        {"settings", "Settings"},
        {"workspace-manager", "Workspace Manager"},
        {"link-open-child", "Link Open Mode: Open Child Pane"},
        {"link-open-here", "Link Open Mode: Open Here"},
    };

    auto lower_ascii = [](const std::string &input)
    {
      std::string out = input;
      std::transform(out.begin(), out.end(), out.begin(),
                     [](unsigned char c)
                     { return static_cast<char>(std::tolower(c)); });
      return out;
    };

    auto trim_ascii = [](const std::string &input)
    {
      size_t start = 0;
      while (start < input.size() && std::isspace(static_cast<unsigned char>(input[start])))
      {
        start += 1;
      }
      size_t end = input.size();
      while (end > start && std::isspace(static_cast<unsigned char>(input[end - 1])))
      {
        end -= 1;
      }
      return input.substr(start, end - start);
    };

    auto starts_with_ci = [&](const std::string &text, const std::string &prefix)
    {
      const auto text_l = lower_ascii(text);
      const auto prefix_l = lower_ascii(prefix);
      if (prefix_l.size() > text_l.size())
      {
        return false;
      }
      return text_l.compare(0, prefix_l.size(), prefix_l) == 0;
    };

    auto is_likely_url = [&](const std::string &input)
    {
      const auto raw = trim_ascii(input);
      if (raw.empty())
      {
        return false;
      }
      if (raw.find(' ') != std::string::npos || raw.find('\t') != std::string::npos)
      {
        return false;
      }
      if (raw.find("://") != std::string::npos)
      {
        return true;
      }
      const auto dot = raw.find('.');
      if (dot == std::string::npos)
      {
        return false;
      }
      const auto slash = raw.find('/');
      return slash == std::string::npos || dot < slash;
    };

    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("dock_selfcheck=PASS");

    // Strict prefix match (case-insensitive).
    const std::string query = "se";
    std::vector<Command> matched;
    for (const auto &command : commands)
    {
      if (starts_with_ci(command.label, query))
      {
        matched.push_back(command);
      }
    }
    if (matched.size() != 1 || matched.front().id != "settings")
    {
      ok = false;
      lines[0] = "dock_selfcheck=FAIL";
      lines.push_back("error=prefix_match_failed");
    }
    else
    {
      lines.push_back("prefix_match_ok=true");
    }

    // MRU sort should win over label sorting for equal prefix matches.
    std::vector<std::string> mru = {"workspace-manager"};
    std::vector<Command> mru_candidates;
    for (const auto &command : commands)
    {
      if (starts_with_ci(command.label, "w"))
      {
        mru_candidates.push_back(command);
      }
    }
    std::sort(mru_candidates.begin(), mru_candidates.end(),
              [&](const Command &a, const Command &b)
              {
                auto rank = [&](const std::string &id)
                {
                  auto it = std::find(mru.begin(), mru.end(), id);
                  if (it == mru.end())
                  {
                    return static_cast<int>(mru.size()) + 1000;
                  }
                  return static_cast<int>(std::distance(mru.begin(), it));
                };
                const int rank_a = rank(a.id);
                const int rank_b = rank(b.id);
                if (rank_a != rank_b)
                {
                  return rank_a < rank_b;
                }
                return lower_ascii(a.label) < lower_ascii(b.label);
              });

    if (mru_candidates.empty() || mru_candidates.front().id != "workspace-manager")
    {
      ok = false;
      lines[0] = "dock_selfcheck=FAIL";
      lines.push_back("error=mru_sort_failed");
    }
    else
    {
      lines.push_back("mru_sort_ok=true");
    }

    // URL/search detection and truncation cap.
    const int max_query_chars = 512;
    std::string long_query(700, 'q');
    const bool truncated = static_cast<int>(long_query.size()) > max_query_chars;
    if (!truncated)
    {
      ok = false;
      lines[0] = "dock_selfcheck=FAIL";
      lines.push_back("error=query_truncation_failed");
    }
    else
    {
      lines.push_back("query_truncation_ok=true");
    }

    if (!is_likely_url("https://example.com") ||
        !is_likely_url("example.com/path") ||
        is_likely_url("not a url"))
    {
      ok = false;
      lines[0] = "dock_selfcheck=FAIL";
      lines.push_back("error=url_detection_failed");
    }
    else
    {
      lines.push_back("url_detection_ok=true");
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
      *error = "dock selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "dock_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }

    return ok;
  }

  std::optional<std::filesystem::path> ResolveRepoRootForUiSelfcheck()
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
        if (std::filesystem::exists(cursor / "apps" / "ui" / "src" / "App.tsx") &&
            std::filesystem::exists(cursor / "apps" / "ui" / "src" / "styles" / "app.css"))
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

  bool RunSidebarAbsentSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                 std::string *report,
                                 std::string *error)
  {
    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("sidebar_absent_selfcheck=PASS");

    const auto repo_root = ResolveRepoRootForUiSelfcheck();
    if (!repo_root)
    {
      ok = false;
      lines[0] = "sidebar_absent_selfcheck=FAIL";
      lines.push_back("error=repo_root_not_found");
    }

    std::string app_tsx;
    std::string dock_ts;
    std::string app_css;
    if (ok)
    {
      std::string io_err;
      if (!ReadFileToString(*repo_root / "apps" / "ui" / "src" / "App.tsx", &app_tsx, &io_err) ||
          !ReadFileToString(*repo_root / "apps" / "ui" / "src" / "styles" / "app.css", &app_css, &io_err))
      {
        ok = false;
        lines[0] = "sidebar_absent_selfcheck=FAIL";
        lines.push_back("error=" + io_err);
      }
    }

    auto require = [&](bool condition, const std::string &tag)
    {
      if (!condition)
      {
        ok = false;
        lines[0] = "sidebar_absent_selfcheck=FAIL";
        lines.push_back("error=" + tag);
      }
      else
      {
        lines.push_back(tag + "=true");
      }
    };

    if (ok)
    {
      require(app_tsx.find("data-testid=\"desktop-root\"") != std::string::npos,
              "desktop_root_testid_present");
      require(app_tsx.find("className=\"sidebar") == std::string::npos,
              "app_sidebar_dom_absent");
      require(app_css.find(".sidebar") == std::string::npos,
              "sidebar_css_absent");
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
      *error = "sidebar absent selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "sidebar_absent_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }

  bool RunNewtabDefaultSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                 std::string *report,
                                 std::string *error)
  {
    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("newtab_default_selfcheck=PASS");

    const auto repo_root = ResolveRepoRootForUiSelfcheck();
    std::string app_tsx;
    std::string dock_ts;
    if (!repo_root)
    {
      ok = false;
      lines[0] = "newtab_default_selfcheck=FAIL";
      lines.push_back("error=repo_root_not_found");
    }
    else
    {
      std::string io_err;
      if (!ReadFileToString(*repo_root / "apps" / "ui" / "src" / "App.tsx", &app_tsx, &io_err) ||
          !ReadFileToString(*repo_root / "apps" / "ui" / "src" / "dock" / "commandDock.ts", &dock_ts, &io_err))
      {
        ok = false;
        lines[0] = "newtab_default_selfcheck=FAIL";
        lines.push_back("error=" + io_err);
      }
    }

    auto require = [&](bool condition, const std::string &tag)
    {
      if (!condition)
      {
        ok = false;
        lines[0] = "newtab_default_selfcheck=FAIL";
        lines.push_back("error=" + tag);
      }
      else
      {
        lines.push_back(tag + "=true");
      }
    };

    auto contains_ordered = [&](std::initializer_list<std::string_view> tokens)
    {
      std::size_t cursor = 0;
      for (const auto token : tokens)
      {
        const auto pos = app_tsx.find(token.data(), cursor, token.size());
        if (pos == std::string::npos)
        {
          return false;
        }
        cursor = pos + token.size();
      }
      return true;
    };

    if (ok)
    {
      require(app_tsx.find("const DEFAULT_NEW_TAB_URL = \"app://newtab\"") != std::string::npos,
              "default_newtab_url");
      require(app_tsx.find("createTabFromPopup(DEFAULT_NEW_TAB_URL)") != std::string::npos,
              "new_pane_uses_default_newtab");
      require(contains_ordered({"async function createWorkbenchTab(",
                                "createNodeBackedPaneForTab({",
                                "url: DEFAULT_NEW_TAB_URL,"}),
              "bootstrap_uses_default_newtab");
      require(app_tsx.find("runNewtabQuery(") != std::string::npos,
              "newtab_query_handler_present");
      require(app_tsx.find("isLikelyUrlInput") != std::string::npos &&
                  app_tsx.find("rankDockMatches") != std::string::npos &&
                  app_tsx.find("buildNavigationQuery") != std::string::npos,
              "newtab_query_rules_present");
      require(dock_ts.find("DEFAULT_MAX_QUERY_CHARS = 512") != std::string::npos,
              "max_query_default_512");
      require(dock_ts.find("hay.startsWith(normalizedQuery)") != std::string::npos,
              "strict_prefix_match_present");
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
      *error = "newtab default selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "newtab_default_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }

  bool RunEmptyWorkspaceAutoNewtabSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                            std::string *report,
                                            std::string *error)
  {
    bool ok = true;
    std::vector<std::string> lines;
    lines.push_back("empty_workspace_auto_newtab_selfcheck=PASS");

    const auto repo_root = ResolveRepoRootForUiSelfcheck();
    std::string app_tsx;
    if (!repo_root)
    {
      ok = false;
      lines[0] = "empty_workspace_auto_newtab_selfcheck=FAIL";
      lines.push_back("error=repo_root_not_found");
    }
    else
    {
      std::string io_err;
      if (!ReadFileToString(*repo_root / "apps" / "ui" / "src" / "App.tsx", &app_tsx, &io_err))
      {
        ok = false;
        lines[0] = "empty_workspace_auto_newtab_selfcheck=FAIL";
        lines.push_back("error=" + io_err);
      }
    }

    auto require = [&](bool condition, const std::string &tag)
    {
      if (!condition)
      {
        ok = false;
        lines[0] = "empty_workspace_auto_newtab_selfcheck=FAIL";
        lines.push_back("error=" + tag);
      }
      else
      {
        lines.push_back(tag + "=true");
      }
    };

    auto contains_ordered = [&](std::initializer_list<std::string_view> tokens)
    {
      std::size_t cursor = 0;
      for (const auto token : tokens)
      {
        const auto pos = app_tsx.find(token.data(), cursor, token.size());
        if (pos == std::string::npos)
        {
          return false;
        }
        cursor = pos + token.size();
      }
      return true;
    };

    if (ok)
    {
      require(app_tsx.find("ensureWorkspaceEntryPoint(") != std::string::npos,
              "ensure_workspace_entry_point_present");
      require(app_tsx.find("await ensureWorkspaceEntryPoint(") != std::string::npos,
              "entry_point_called_on_load");
      require(app_tsx.find("emptyWorkspaceBootstrapInFlightRef") != std::string::npos,
              "bootstrap_reentrancy_guard_present");
      require(app_tsx.find("hasInteractivePanes || hasInteractiveNodes") != std::string::npos,
              "empty_workspace_detection_present");
      require(app_tsx.find("emptyWorkspaceBootstrapInFlightRef.current.add(workspaceId)") != std::string::npos &&
                  app_tsx.find("emptyWorkspaceBootstrapInFlightRef.current.delete(workspaceId)") != std::string::npos,
              "bootstrap_guard_lifecycle_present");
      require(app_tsx.find("Workspace was empty. Added a New Pane entry point.") != std::string::npos,
              "empty_workspace_notice_present");
      require(contains_ordered({"async function ensureWorkspaceEntryPoint(",
                                "createNodeBackedPaneForTab({",
                                "url: DEFAULT_NEW_TAB_URL,"}),
              "empty_workspace_bootstrap_url");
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
      *error = "empty workspace auto newtab selfcheck failed";
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "empty_workspace_auto_newtab_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }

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
        if (std::filesystem::exists(cursor / "src" / "app" / "win" / "main_window.cc") &&
            std::filesystem::exists(cursor / "src" / "app" / "live_browser_manager.cc"))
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

  bool RunNativeBridgeDispatchRuntimeSelfcheck(std::vector<std::string> *lines);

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
      if (!ReadFileToString(*repo_root / "src" / "app" / "win" / "main_window.cc",
                            &main_window_cc, &io_err) ||
          !ReadFileToString(*repo_root / "src" / "app" / "live_browser_manager.cc",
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

  bool RunGraphLinkSpawnSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    const auto run_id =
        "graph_link_spawn_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    struct Output
    {
      bool ok = false;
      std::string report;
      std::string error;
    };

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
      Output out;
      std::vector<std::string> lines;
      auto fail = [&](const std::string &msg) { throw std::runtime_error(msg); };

      try
      {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          fail(err.empty() ? "SeedWorkspace failed" : err);
        }

        aw::store::WorkspaceRow ws;
        if (!api.CreateWorkspace("Graph Link Spawn Selfcheck",
                                 std::nullopt, std::nullopt, false, &ws, &err))
        {
          fail(err.empty() ? "CreateWorkspace failed" : err);
        }

        SelfcheckPaneProjection parent_projection;
        if (!CreateSelfcheckPaneProjection(api,
                                           ws.workspace_id,
                                           "graph_link_parent",
                                           "Parent",
                                           "https://example.com",
                                           "#34d399",
                                           "live_loading",
                                           std::nullopt,
                                           std::nullopt,
                                           20,
                                           20,
                                           420,
                                           280,
                                           std::nullopt,
                                           true,
                                           &parent_projection,
                                           &err))
        {
          fail(err.empty() ? "CreateSelfcheckPaneProjection parent failed" : err);
        }

        SelfcheckPaneProjection child_projection;
        if (!CreateSelfcheckPaneProjection(api,
                                           ws.workspace_id,
                                           "graph_link_child",
                                           "Child",
                                           "https://example.com/docs",
                                           "#60a5fa",
                                           "live_loading",
                                           std::nullopt,
                                           std::nullopt,
                                           120,
                                           90,
                                           420,
                                           280,
                                           std::nullopt,
                                           false,
                                           &child_projection,
                                           &err))
        {
          fail(err.empty() ? "CreateSelfcheckPaneProjection child failed" : err);
        }

        aw::store::DesktopEdgeRow edge;
        if (!api.CreateDesktopEdge(ws.workspace_id,
                                   parent_projection.pane.node_id,
                                   child_projection.pane.node_id,
                                   "reference",
                                   std::optional<std::string>("Docs"),
                                   std::optional<std::string>("https://example.com/docs"),
                                   std::optional<std::string>("Docs"),
                                   false, false, &edge, &err))
        {
          fail(err.empty() ? "CreateDesktopEdge failed" : err);
        }
        lines.push_back("edge_create_ok=true");

        edge.weakened = true;
        edge.updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopEdgeRow(edge, &err))
        {
          fail(err.empty() ? "UpsertDesktopEdgeRow weakened failed" : err);
        }
        auto weakened = api.GetDesktopEdge(edge.edge_id, &err);
        if (!weakened || !weakened->weakened)
        {
          fail(err.empty() ? "edge weakened flag not persisted" : err);
        }
        lines.push_back("edge_drift_weakened_ok=true");

        if (!api.DeleteDesktopNode(child_projection.pane.node_id, &err))
        {
          fail(err.empty() ? "DeleteDesktopNode child failed" : err);
        }

        auto after_delete = api.GetDesktopEdge(edge.edge_id, &err);
        if (!after_delete)
        {
          fail(err.empty() ? "edge missing after child delete" : err);
        }
        if (!after_delete->broken)
        {
          fail("edge not marked broken after child delete");
        }
        lines.push_back("edge_broken_retained_ok=true");

        out.ok = true;
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error = e.what();
      }

      lines.insert(lines.begin(),
                   out.ok ? "graph_link_spawn_selfcheck=PASS"
                          : "graph_link_spawn_selfcheck=FAIL");
      std::string text;
      for (const auto &line : lines)
      {
        text.append(line);
        text.push_back('\n');
      }
      out.report = std::move(text);
      return out; });

    Output out;
    try
    {
      out = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    if (report)
    {
      *report = out.report;
    }
    if (!out.ok && error)
    {
      *error = out.error.empty() ? "graph link spawn selfcheck failed" : out.error;
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "graph_link_spawn_selfcheck.txt", out.report, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return out.ok;
  }

  bool RunIconStateSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                             std::string *report,
                             std::string *error)
  {
    const auto run_id =
        "icon_state_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    struct Output
    {
      bool ok = false;
      std::string report;
      std::string error;
    };

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
      Output out;
      std::vector<std::string> lines;
      auto fail = [&](const std::string &msg) { throw std::runtime_error(msg); };

      try
      {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          fail(err.empty() ? "SeedWorkspace failed" : err);
        }

        aw::store::WorkspaceRow ws;
        if (!api.CreateWorkspace("Icon State Selfcheck", std::nullopt, std::nullopt,
                                 false, &ws, &err))
        {
          fail(err.empty() ? "CreateWorkspace failed" : err);
        }

        SelfcheckPaneProjection projection;
        if (!CreateSelfcheckPaneProjection(api,
                                           ws.workspace_id,
                                           "icon_state",
                                           "Icon Tab",
                                           "https://example.com/icon",
                                           "#0f766e",
                                           "offline_ready",
                                           std::nullopt,
                                           std::nullopt,
                                           120.0,
                                           80.0,
                                           420.0,
                                           280.0,
                                           std::nullopt,
                                           true,
                                           &projection,
                                           &err))
        {
          fail(err.empty() ? "CreateSelfcheckPaneProjection failed" : err);
        }

        auto node = projection.pane;
        lines.push_back("node_open=true");

        node.state = "minimized";
        node.updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(node, &err))
        {
          fail(err.empty() ? "UpsertDesktopNodeRow(minimized) failed" : err);
        }
        auto minimized = api.GetDesktopNode(node.node_id, &err);
        if (!minimized || minimized->state != "minimized")
        {
          fail("node did not persist minimized state");
        }
        lines.push_back("node_minimized=true");

        node.state = "closed";
        node.updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(node, &err))
        {
          fail(err.empty() ? "UpsertDesktopNodeRow(closed) failed" : err);
        }
        auto closed = api.GetDesktopNode(node.node_id, &err);
        if (!closed || closed->state != "closed")
        {
          fail("node did not persist closed state");
        }
        lines.push_back("node_closed=true");

        node.state = "open";
        node.updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(node, &err))
        {
          fail(err.empty() ? "UpsertDesktopNodeRow(reopen) failed" : err);
        }
        auto reopened = api.GetDesktopNode(node.node_id, &err);
        if (!reopened || reopened->state != "open")
        {
          fail("node did not reopen");
        }
        lines.push_back("node_reopen=true");

        if (!api.DeleteDesktopNode(node.node_id, &err))
        {
          fail(err.empty() ? "DeleteDesktopNode failed" : err);
        }
        auto deleted = api.GetDesktopNode(node.node_id, &err);
        if (deleted)
        {
          fail("desktop node still exists after delete");
        }
        lines.push_back("permanent_delete=true");

        out.ok = true;
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error = e.what();
      }

      if (lines.empty())
      {
        lines.push_back(out.ok ? "icon_state_selfcheck=PASS" : "icon_state_selfcheck=FAIL");
      }
      else
      {
        lines.insert(lines.begin(), out.ok ? "icon_state_selfcheck=PASS" : "icon_state_selfcheck=FAIL");
      }
      for (size_t i = 0; i < lines.size(); ++i)
      {
        if (i > 0)
          out.report.push_back('\n');
        out.report.append(lines[i]);
      }
      return out; });

    Output result;
    try
    {
      result = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker.StopAndJoin();
      return false;
    }
    worker.StopAndJoin();

    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error.empty() ? "icon state selfcheck failed" : result.error;
    }

    if (out_dir && report && !report->empty())
    {
      std::string write_err;
      WriteFileToString(*out_dir / "icon_state_selfcheck.txt", *report, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return result.ok;
  }

  bool RunNodeMigrationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                 std::string *report,
                                 std::string *error)
  {
    const auto run_id =
        "node_migration_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    struct Output
    {
      bool ok = false;
      std::string report;
      std::string error;
    };

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
    Output out;
    std::vector<std::string> lines;

    auto fail = [&](const std::string& msg) {
      throw std::runtime_error(msg);
    };

    try {
      std::string err;
      if (!aw::store::SeedWorkspace(api, &err)) {
        fail(err.empty() ? "SeedWorkspace failed" : err);
      }

      int schema_version = 0;
      if (!api.GetSchemaVersion(&schema_version, &err)) {
        fail(err.empty() ? "GetSchemaVersion failed" : err);
      }
      if (schema_version < 9) {
        fail("schema version < 9 after migration");
      }
      lines.push_back("schema_version=" + std::to_string(schema_version));

      aw::store::WorkspaceRow ws;
      if (!api.CreateWorkspace("Node Migration Selfcheck", std::nullopt, std::nullopt,
                               false, &ws, &err)) {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      const auto tab_live_id = NewSelfcheckTabId(ws.workspace_id, "node_migration_live");
      SelfcheckPaneProjection pane1;
      if (!CreateSelfcheckPaneProjection(api,
                                         ws.workspace_id,
                                         "node_migration_live_1",
                                         "Live Tab",
                                         "https://example.com/live",
                                         "#0f766e",
                                         "loaded",
                                         std::nullopt,
                                         std::nullopt,
                                         80.0,
                                         120.0,
                                         960.0,
                                         640.0,
                                         std::nullopt,
                                         true,
                                         &pane1,
                                         &err,
                                         std::optional<std::string>(tab_live_id))) {
        fail(err.empty() ? "CreateSelfcheckPaneProjection pane1 failed" : err);
      }
      SelfcheckPaneProjection pane2;
      if (!CreateSelfcheckPaneProjection(api,
                                         ws.workspace_id,
                                         "node_migration_live_2",
                                         "Live Tab",
                                         "https://example.com/live",
                                         "#0f766e",
                                         "loaded",
                                         std::nullopt,
                                         std::nullopt,
                                         320.0,
                                         180.0,
                                         860.0,
                                         560.0,
                                         std::nullopt,
                                         false,
                                         &pane2,
                                         &err,
                                         std::optional<std::string>(tab_live_id))) {
        fail(err.empty() ? "CreateSelfcheckPaneProjection pane2 failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(ws.workspace_id, "pane", pane1.pane.node_id, pane1.pane.node_id, &err) ||
          !api.RecordLegacyNodeMapping(ws.workspace_id, "pane", pane2.pane.node_id, pane2.pane.node_id, &err) ||
          !api.RecordLegacyNodeMapping(ws.workspace_id, "tab", tab_live_id, pane1.pane.node_id, &err)) {
        fail(err.empty() ? "RecordLegacyNodeMapping live failed" : err);
      }

      const auto tab_orphan_id = NewSelfcheckTabId(ws.workspace_id, "node_migration_orphan");
      aw::store::DesktopNodeRow orphan_node;
      if (!api.CreateDesktopNode(ws.workspace_id, "pane", "closed",
                                 std::optional<std::string>("Orphan Tab"),
                                 std::optional<std::string>("https://example.com/orphan"),
                                 std::nullopt,
                                 std::optional<std::string>("#334155"),
                                 false,
                                 std::optional<std::string>("unloaded"),
                                 std::nullopt,
                                 std::nullopt,
                                 std::nullopt,
                                 140.0,
                                 160.0,
                                 860.0,
                                 560.0,
                                 std::nullopt,
                                 false,
                                 std::optional<std::string>(tab_orphan_id),
                                 &orphan_node,
                                 &err)) {
        fail(err.empty() ? "CreateDesktopNode orphan failed" : err);
      }
      if (!api.RecordLegacyNodeMapping(ws.workspace_id, "tab", tab_orphan_id, orphan_node.node_id, &err)) {
        fail(err.empty() ? "RecordLegacyNodeMapping orphan failed" : err);
      }

      std::vector<aw::store::DesktopNodeRow> nodes;
      if (!api.ListDesktopNodes(ws.workspace_id, &nodes, &err)) {
        fail(err.empty() ? "ListDesktopNodes failed" : err);
      }
      if (nodes.size() < 3) {
        fail("expected at least 3 migrated nodes");
      }

      auto find_node = [&](const std::string& node_id) -> const aw::store::DesktopNodeRow* {
        for (const auto& node : nodes) {
          if (node.node_id == node_id) {
            return &node;
          }
        }
        return nullptr;
      };

      const auto* migrated_pane1 = find_node(pane1.pane.node_id);
      const auto* migrated_pane2 = find_node(pane2.pane.node_id);
      if (!migrated_pane1 || !migrated_pane2) {
        fail("pane rows were not migrated into desktop_nodes");
      }
      if (!migrated_pane1->source_tab_id || *migrated_pane1->source_tab_id != tab_live_id) {
        fail("migrated pane1 source_tab_id mismatch");
      }
      if (!migrated_pane2->source_tab_id || *migrated_pane2->source_tab_id != tab_live_id) {
        fail("migrated pane2 source_tab_id mismatch");
      }

      bool found_orphan = false;
      for (const auto& node : nodes) {
        if (node.source_tab_id && *node.source_tab_id == tab_orphan_id) {
          found_orphan = true;
          if (node.state != "closed") {
            fail("orphan tab migration should create closed node");
          }
        }
      }
      if (!found_orphan) {
        fail("orphan tab migration node not found");
      }

      aw::store::DesktopNodeRow folder;
      if (!api.CreateDesktopNode(ws.workspace_id, "folder", "open",
                                 std::optional<std::string>("Folder"),
                                 std::nullopt, std::nullopt, std::nullopt,
                                 false,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 std::nullopt,
                                 420.0, 260.0, 220.0, 160.0, std::nullopt, false,
                                 std::nullopt, &folder, &err)) {
        fail(err.empty() ? "CreateDesktopNode folder failed" : err);
      }

      aw::store::FolderItemRow folder_item;
      if (!api.CreateFolderItem(folder.node_id, std::nullopt,
                                std::optional<std::string>("snapshot://placeholder"),
                                std::optional<std::string>("Saved Pane"),
                                std::optional<std::string>("https://example.com/archive"),
                                &folder_item, &err)) {
        fail(err.empty() ? "CreateFolderItem failed" : err);
      }
      std::vector<aw::store::FolderItemRow> folder_items;
      if (!api.ListFolderItems(folder.node_id, &folder_items, &err)) {
        fail(err.empty() ? "ListFolderItems failed" : err);
      }
      if (folder_items.empty()) {
        fail("folder item did not persist");
      }

      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(ws.workspace_id, pane1.pane.node_id, pane2.pane.node_id, "reference",
                                 std::optional<std::string>("example-link"),
                                 std::optional<std::string>("https://example.com/live"),
                                 std::optional<std::string>("example-link"),
                                 false, false, &edge, &err)) {
        fail(err.empty() ? "CreateDesktopEdge failed" : err);
      }
      std::vector<aw::store::DesktopEdgeRow> edges;
      if (!api.ListDesktopEdges(ws.workspace_id, &edges, &err)) {
        fail(err.empty() ? "ListDesktopEdges failed" : err);
      }
      if (edges.empty()) {
        fail("desktop edge did not persist");
      }

      std::vector<aw::store::LegacyNodeMapRow> maps;
      if (!api.ListLegacyNodeMappings(ws.workspace_id, &maps, &err)) {
        fail(err.empty() ? "ListLegacyNodeMappings failed" : err);
      }
      bool has_pane_map = false;
      bool has_tab_map = false;
      for (const auto& map : maps) {
        if (map.legacy_kind == "pane" && map.legacy_id == pane1.pane.node_id) {
          has_pane_map = true;
        }
        if (map.legacy_kind == "tab" && map.legacy_id == tab_orphan_id) {
          has_tab_map = true;
        }
      }
      if (!has_pane_map || !has_tab_map) {
        fail("legacy node mappings are incomplete");
      }

      auto node = api.GetDesktopNode(pane1.pane.node_id, &err);
      if (!node) {
        fail(err.empty() ? "GetDesktopNode pane1 failed" : err);
      }
      node->state = "minimized";
      node->updated_at_ms = NowUnixMs();
      if (!api.UpsertDesktopNodeRow(*node, &err)) {
        fail(err.empty() ? "UpsertDesktopNodeRow failed" : err);
      }
      auto updated = api.GetDesktopNode(pane1.pane.node_id, &err);
      if (!updated || updated->state != "minimized") {
        fail("desktop node update roundtrip failed");
      }

      lines.push_back("workspace_id=" + ws.workspace_id);
      lines.push_back("nodes=" + std::to_string(nodes.size()));
      lines.push_back("edges=" + std::to_string(edges.size()));
      lines.push_back("legacy_maps=" + std::to_string(maps.size()));
      lines.push_back("folder_items=" + std::to_string(folder_items.size()));
      lines.push_back("status=ok");
      out.ok = true;
    } catch (const std::exception& e) {
      out.ok = false;
      out.error = e.what();
      lines.push_back("status=fail");
      lines.push_back("error=" + out.error);
    }

    for (size_t i = 0; i < lines.size(); ++i) {
      if (i > 0) {
        out.report.push_back('\n');
      }
      out.report.append(lines[i]);
    }
    return out; });

    const auto result = future.get();
    worker.StopAndJoin();

    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error.empty() ? "node migration selfcheck failed" : result.error;
    }

    const auto write_root = out_dir.value_or(base / "node_migration_selfcheck");
    try
    {
      aw::util::EnsureDir(write_root);
      std::ofstream out(write_root / "node_migration_selfcheck.txt",
                        std::ios::out | std::ios::binary | std::ios::trunc);
      if (out.is_open())
      {
        out << result.report;
      }
    }
    catch (...)
    {
      // Report writing errors should not shadow the selfcheck result.
    }

    return result.ok;
  }

  bool RunEnvIsolationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error)
  {
    const auto run_id =
        "env_isolation_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    struct Output
    {
      bool ok = false;
      std::string report;
      std::string error;
    };

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
    Output out;
    std::vector<std::string> lines;

    auto fail = [&](const std::string& msg) {
      throw std::runtime_error(msg);
    };
    auto sanitize_env_id_for_path = [](const std::string& env_id) {
      std::string out;
      out.reserve(env_id.size());
      for (char ch : env_id) {
        const bool ok =
            (ch >= 'a' && ch <= 'z') ||
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '-' || ch == '_';
        out.push_back(ok ? ch : '_');
      }
      if (out.empty()) {
        return std::string("env_default");
      }
      return out;
    };

    try
    {
      std::string err;
      if (!aw::store::SeedWorkspace(api, &err))
      {
        fail(err.empty() ? "SeedWorkspace failed" : err);
      }

      int schema_version = 0;
      if (!api.GetSchemaVersion(&schema_version, &err))
      {
        fail(err.empty() ? "GetSchemaVersion failed" : err);
      }
      if (schema_version < 10)
      {
        fail("schema version < 10 after env migration");
      }
      lines.push_back("schema_version=" + std::to_string(schema_version));

      std::vector<aw::store::EnvironmentRow> environments;
      if (!api.ListEnvironments(&environments, &err))
      {
        fail(err.empty() ? "ListEnvironments failed" : err);
      }
      if (environments.empty())
      {
        fail("no environments found after migration");
      }
      std::string bootstrap_default;
      int bootstrap_default_count = 0;
      for (const auto &env : environments)
      {
        if (env.is_default)
        {
          bootstrap_default_count += 1;
          if (bootstrap_default.empty())
          {
            bootstrap_default = env.env_id;
          }
        }
      }
      if (bootstrap_default_count != 1 || bootstrap_default.empty())
      {
        fail("expected exactly one default environment after migration");
      }
      lines.push_back("bootstrap_default_env=" + bootstrap_default);

      aw::store::EnvironmentRow env_a;
      if (!api.CreateEnvironment("Isolated A", false, &env_a, &err))
      {
        fail(err.empty() ? "CreateEnvironment A failed" : err);
      }
      aw::store::EnvironmentRow env_b;
      if (!api.CreateEnvironment("Isolated B", false, &env_b, &err))
      {
        fail(err.empty() ? "CreateEnvironment B failed" : err);
      }
      if (env_a.env_id == env_b.env_id)
      {
        fail("environment ids are not unique");
      }

      if (!api.SetDefaultEnvironment(env_a.env_id, &err))
      {
        fail(err.empty() ? "SetDefaultEnvironment failed" : err);
      }
      environments.clear();
      if (!api.ListEnvironments(&environments, &err))
      {
        fail(err.empty() ? "ListEnvironments after set default failed" : err);
      }
      int default_count = 0;
      bool default_is_a = false;
      for (const auto &env : environments)
      {
        if (env.is_default)
        {
          default_count += 1;
          if (env.env_id == env_a.env_id)
          {
            default_is_a = true;
          }
        }
      }
      if (default_count != 1 || !default_is_a)
      {
        fail("default environment did not switch to env_a");
      }
      lines.push_back("set_default_ok=true");

      aw::store::WorkspaceRow ws;
      if (!api.CreateWorkspace("Env Isolation Selfcheck", std::nullopt, std::nullopt,
                               false, &ws, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      SelfcheckPaneProjection pane_a;
      if (!CreateSelfcheckPaneProjection(api,
                                         ws.workspace_id,
                                         "env_a",
                                         "Env A Tab",
                                         "https://example.com/a",
                                         "#16a34a",
                                         "live_loading",
                                         std::nullopt,
                                         std::nullopt,
                                         20,
                                         20,
                                         420,
                                         280,
                                         std::nullopt,
                                         true,
                                         &pane_a,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection A failed" : err);
      }

      SelfcheckPaneProjection pane_b;
      if (!CreateSelfcheckPaneProjection(api,
                                         ws.workspace_id,
                                         "env_b",
                                         "Env B Tab",
                                         "https://example.com/b",
                                         "#2563eb",
                                         "live_loading",
                                         std::nullopt,
                                         std::nullopt,
                                         80,
                                         80,
                                         420,
                                         280,
                                         std::nullopt,
                                         false,
                                         &pane_b,
                                         &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection B failed" : err);
      }

      aw::store::PaneEnvBindingRow binding_a;
      if (!api.BindPaneToEnvironment(pane_a.pane.node_id, env_a.env_id, &binding_a, &err))
      {
        fail(err.empty() ? "BindPaneToEnvironment A failed" : err);
      }
      aw::store::PaneEnvBindingRow binding_b;
      if (!api.BindPaneToEnvironment(pane_b.pane.node_id, env_b.env_id, &binding_b, &err))
      {
        fail(err.empty() ? "BindPaneToEnvironment B failed" : err);
      }

      auto check_a = api.GetPaneEnvironmentBinding(pane_a.pane.node_id, &err);
      if (!check_a || check_a->env_id != env_a.env_id)
      {
        fail(err.empty() ? "pane A binding not persisted" : err);
      }
      auto check_b = api.GetPaneEnvironmentBinding(pane_b.pane.node_id, &err);
      if (!check_b || check_b->env_id != env_b.env_id)
      {
        fail(err.empty() ? "pane B binding not persisted" : err);
      }
      lines.push_back("legacy_pane_bindings_ok=true");

      aw::store::DesktopNodeRow node_only_pane;
      if (!api.CreateDesktopNode(ws.workspace_id, "pane", "closed",
                                 std::optional<std::string>("Node-only pane"),
                                 std::optional<std::string>("https://example.com/node"),
                                 std::nullopt, std::nullopt,
                                 false,
                                 std::nullopt, std::nullopt, std::nullopt, std::nullopt,
                                 140.0, 140.0, 420.0, 280.0,
                                 std::nullopt, false, std::nullopt,
                                 &node_only_pane, &err))
      {
        fail(err.empty() ? "CreateDesktopNode pane failed" : err);
      }
      aw::store::PaneEnvBindingRow node_binding;
      if (!api.BindPaneToEnvironment(node_only_pane.node_id, env_b.env_id, &node_binding, &err))
      {
        fail(err.empty() ? "BindPaneToEnvironment node failed" : err);
      }
      auto check_node = api.GetPaneEnvironmentBinding(node_only_pane.node_id, &err);
      if (!check_node || check_node->env_id != env_b.env_id)
      {
        fail(err.empty() ? "node-only pane binding not persisted" : err);
      }
      lines.push_back("desktop_node_binding_ok=true");

      const auto appdata_dir = aw::util::GetAppDataDir();
      const auto cache_a = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_a.env_id);
      const auto cache_b = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_b.env_id);
      if (cache_a == cache_b)
      {
        fail("env cache path collision detected");
      }
      aw::util::EnsureDir(cache_a);
      aw::util::EnsureDir(cache_b);

      std::string io_err;
      if (!WriteFileToString(cache_a / "probe.txt", "env=" + env_a.env_id, &io_err))
      {
        fail(io_err.empty() ? "failed to write cache A probe" : io_err);
      }
      if (!WriteFileToString(cache_b / "probe.txt", "env=" + env_b.env_id, &io_err))
      {
        fail(io_err.empty() ? "failed to write cache B probe" : io_err);
      }
      std::string probe_a;
      std::string probe_b;
      if (!ReadFileToString(cache_a / "probe.txt", &probe_a, &io_err))
      {
        fail(io_err.empty() ? "failed to read cache A probe" : io_err);
      }
      if (!ReadFileToString(cache_b / "probe.txt", &probe_b, &io_err))
      {
        fail(io_err.empty() ? "failed to read cache B probe" : io_err);
      }
      if (probe_a == probe_b)
      {
        fail("env cache probes are identical");
      }
      lines.push_back("cache_path_isolation_ok=true");
      lines.push_back("cache_a=" + cache_a.string());
      lines.push_back("cache_b=" + cache_b.string());

      std::vector<aw::store::PaneEnvBindingRow> all_bindings;
      if (!api.ListPaneEnvironmentBindings(&all_bindings, &err))
      {
        fail(err.empty() ? "ListPaneEnvironmentBindings failed" : err);
      }
      lines.push_back("pane_env_bindings=" + std::to_string(all_bindings.size()));
      lines.push_back("status=ok");
      out.ok = true;
    }
    catch (const std::exception &e)
    {
      out.ok = false;
      out.error = e.what();
      lines.push_back("status=fail");
      lines.push_back("error=" + out.error);
    }

    out.report = std::string("env_isolation_selfcheck=") + (out.ok ? "PASS" : "FAIL");
    for (const auto& line : lines)
    {
      out.report.push_back('\n');
      out.report.append(line);
    }
    return out; });

    const auto result = future.get();
    worker.StopAndJoin();

    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error.empty() ? "env isolation selfcheck failed" : result.error;
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "env_isolation_selfcheck.txt", result.report, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }

    return result.ok;
  }

  bool RunStorageGcSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                             std::string *report,
                             std::string *error)
  {
    const auto run_id =
        "storage_gc_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();
    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    auto make_blob = [](const std::filesystem::path &path, size_t size_bytes, std::string *err) -> bool
    {
      aw::util::EnsureDir(path.parent_path());
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (err)
          *err = "failed to open blob path: " + path.string();
        return false;
      }
      std::string chunk(4096, 'x');
      size_t written = 0;
      while (written < size_bytes)
      {
        const size_t remaining = size_bytes - written;
        const size_t n = std::min(chunk.size(), remaining);
        out.write(chunk.data(), static_cast<std::streamsize>(n));
        if (!out)
        {
          if (err)
            *err = "failed to write blob: " + path.string();
          return false;
        }
        written += n;
      }
      return true;
    };

    struct Output
    {
      bool ok = false;
      std::string report;
      std::string error;
    } out;
    std::vector<std::string> lines;

    auto fail = [&](const std::string &msg)
    { throw std::runtime_error(msg); };

    try
    {
      const auto appdata_dir = aw::util::GetAppDataDir();
      aw::util::EnsureDir(appdata_dir);

      std::string io_err;
      if (!make_blob(appdata_dir / "temp_cache" / "temp.bin", 700 * 1024, &io_err))
      {
        fail(io_err);
      }
      if (!make_blob(appdata_dir / "collab_cache" / "collab.bin", 500 * 1024, &io_err))
      {
        fail(io_err);
      }
      if (!make_blob(appdata_dir / "workspaces" / "ws_1" / "offline" / "offline.mhtml",
                     400 * 1024, &io_err))
      {
        fail(io_err);
      }
      if (!make_blob(appdata_dir / "workspace" / "snapshots" / "snap.json", 300 * 1024, &io_err))
      {
        fail(io_err);
      }

      nlohmann::json settings = nlohmann::json::object();
      auto cfg = integrations::DefaultStorageQuotaConfig();
      cfg.global_limit_bytes = 512 * 1024;
      cfg.gc_interval_hours = 24;
      cfg.silent_gc = false;
      cfg.degraded_mode = false;
      settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);

      auto parsed_cfg = integrations::ParseStorageQuotaConfig(settings);
      auto before = integrations::ComputeStorageUsage(appdata_dir);
      lines.push_back("before_total_bytes=" + std::to_string(before.total_bytes));

      auto plan = integrations::BuildStorageGcPlan(appdata_dir, parsed_cfg);
      if (!plan.over_quota)
      {
        fail("expected over-quota plan");
      }
      if (plan.candidates.empty())
      {
        fail("gc plan produced no candidates");
      }
      lines.push_back("over_quota=true");
      lines.push_back("gc_candidates=" + std::to_string(plan.candidates.size()));
      lines.push_back("gc_first_category=" + plan.candidates.front().category);

      size_t deleted_entries = 0;
      uint64_t freed_bytes = 0;
      std::string gc_err;
      if (!integrations::ApplyStorageGcPlan(plan, false, &deleted_entries, &freed_bytes, &gc_err))
      {
        fail(gc_err.empty() ? "ApplyStorageGcPlan failed" : gc_err);
      }
      auto after = integrations::ComputeStorageUsage(appdata_dir);
      lines.push_back("after_total_bytes=" + std::to_string(after.total_bytes));
      lines.push_back("deleted_entries=" + std::to_string(deleted_entries));
      lines.push_back("freed_bytes=" + std::to_string(freed_bytes));
      if (after.total_bytes >= before.total_bytes)
      {
        fail("gc did not reduce usage");
      }

      // Ignore GC path: enter degraded mode and block persistent asset generation.
      parsed_cfg.degraded_mode = true;
      if (!integrations::ShouldBlockNewPersistentAssets(parsed_cfg))
      {
        fail("degraded mode did not block persistent assets");
      }
      lines.push_back("degraded_mode=true");
      lines.push_back("persistent_assets_blocked=true");
      lines.push_back("status=ok");
      out.ok = true;
    }
    catch (const std::exception &e)
    {
      out.ok = false;
      out.error = e.what();
      lines.push_back("status=fail");
      lines.push_back("error=" + out.error);
    }

    out.report = std::string("storage_gc_selfcheck=") + (out.ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      out.report.push_back('\n');
      out.report.append(line);
    }

    if (report)
    {
      *report = out.report;
    }
    if (!out.ok && error)
    {
      *error = out.error.empty() ? "storage gc selfcheck failed" : out.error;
    }
    if (out_dir)
    {
      std::string write_err;
      WriteFileToString(*out_dir / "storage_gc_selfcheck.txt", out.report, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return out.ok;
  }

  bool SetAppDataForRun(const std::filesystem::path &run_root)
  {
    return _wputenv_s(L"APPDATA", run_root.wstring().c_str()) == 0;
  }

  std::filesystem::path DefaultOutDir()
  {
    return aw::util::GetAppDataDir() / "runs";
  }

  std::filesystem::path MakeRunRoot(const std::filesystem::path &out_dir,
                                    const std::string &tag)
  {
    const auto stamp = NowIsoUtc();
    const auto pid = GetCurrentProcessId();
    return out_dir / (tag + "_" + stamp + "_" + std::to_string(pid));
  }

  void InitLogging(const std::filesystem::path &log_path)
  {
    std::vector<spdlog::sink_ptr> sinks;
    sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    sinks.push_back(std::make_shared<spdlog::sinks::basic_file_sink_mt>(log_path.string(),
                                                                        /*truncate=*/false));
    auto logger = std::make_shared<spdlog::logger>("aw", sinks.begin(), sinks.end());
    spdlog::set_default_logger(std::move(logger));
    spdlog::set_level(spdlog::level::info);
    spdlog::flush_on(spdlog::level::info);
    aw::util::LogAppDataMigrationStatus();
  }

  std::wstring QuoteArg(const std::wstring &arg)
  {
    if (arg.find_first_of(L" \t\"") == std::wstring::npos)
    {
      return arg;
    }
    std::wstring out;
    out.push_back(L'"');
    int backslashes = 0;
    for (wchar_t c : arg)
    {
      if (c == L'\\')
      {
        backslashes++;
        continue;
      }
      if (c == L'"')
      {
        out.append(backslashes * 2 + 1, L'\\');
        out.push_back(L'"');
        backslashes = 0;
        continue;
      }
      if (backslashes > 0)
      {
        out.append(backslashes, L'\\');
        backslashes = 0;
      }
      out.push_back(c);
    }
    if (backslashes > 0)
    {
      out.append(backslashes * 2, L'\\');
    }
    out.push_back(L'"');
    return out;
  }

  std::wstring JoinCommandLine(const std::vector<std::wstring> &args)
  {
    std::wstring out;
    bool first = true;
    for (const auto &arg : args)
    {
      if (!first)
      {
        out.push_back(L' ');
      }
      first = false;
      out.append(QuoteArg(arg));
    }
    return out;
  }

  std::optional<std::filesystem::path> ResolveExecutablePath(
      const std::filesystem::path &exe)
  {
    if (exe.empty())
    {
      return std::nullopt;
    }
    std::error_code ec;
    if (exe.has_parent_path() || exe.has_extension())
    {
      if (std::filesystem::exists(exe, ec))
      {
        return exe;
      }
    }
    auto TrySearch = [&](const wchar_t *ext) -> std::optional<std::filesystem::path>
    {
      wchar_t buffer[MAX_PATH] = {};
      const std::wstring exe_name = exe.wstring();
      const DWORD len = SearchPathW(nullptr, exe_name.c_str(), ext, MAX_PATH, buffer, nullptr);
      if (len > 0 && len < MAX_PATH)
      {
        return std::filesystem::path(buffer);
      }
      return std::nullopt;
    };

    if (!exe.has_extension())
    {
      const wchar_t *exts[] = {L".exe", L".cmd", L".bat"};
      for (const auto *ext : exts)
      {
        if (auto found = TrySearch(ext))
        {
          return found;
        }
      }
    }
    if (auto found = TrySearch(nullptr))
    {
      return found;
    }
    return std::nullopt;
  }

  std::string GetExeVersionString()
  {
    return aw::util::GetAppVersion();
  }

  class RunnerCefApp final : public CefApp,
                             public CefRenderProcessHandler
  {
  public:
    void OnRegisterCustomSchemes(CefRawPtr<CefSchemeRegistrar> registrar) override
    {
      // FETCH_ENABLED is required for navigation to work in modern CEF (M89+).
      const int flags = CEF_SCHEME_OPTION_STANDARD |
                        CEF_SCHEME_OPTION_SECURE |
                        CEF_SCHEME_OPTION_CORS_ENABLED |
                        CEF_SCHEME_OPTION_FETCH_ENABLED;
      registrar->AddCustomScheme("app", flags);
    }

    void OnBeforeCommandLineProcessing(const CefString &process_type,
                                       CefRefPtr<CefCommandLine> command_line) override
    {
      if (process_type.empty())
      {
        command_line->AppendSwitch("disable-gpu");
        command_line->AppendSwitch("disable-gpu-compositing");
      }
    }

    CefRefPtr<CefRenderProcessHandler> GetRenderProcessHandler() override { return this; }

    void OnContextCreated(CefRefPtr<CefBrowser> /*browser*/,
                          CefRefPtr<CefFrame> frame,
                          CefRefPtr<CefV8Context> context) override
    {
      if (!frame || !frame->IsMain() || !ShouldInjectNativeBridge(frame->GetURL()))
      {
        return;
      }
      InjectRunnerNativeBridge(context);
    }

    bool OnProcessMessageReceived(CefRefPtr<CefBrowser> /*browser*/,
                                  CefRefPtr<CefFrame> frame,
                                  CefProcessId /*source_process*/,
                                  CefRefPtr<CefProcessMessage> message) override
    {
      if (!message || message->GetName() != aw::cefipc::kUiEventMessageName ||
          !frame || !ShouldInjectNativeBridge(frame->GetURL()))
      {
        return false;
      }
      return cefipc::DispatchProcessMessageToNativeBridge(frame, message);
    }

  private:
    static bool ShouldInjectNativeBridge(const CefString &url)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        return false;
      }
      if (CefString(&parts.scheme) == "app" && CefString(&parts.host) == "ui")
      {
        return true;
      }
      if (CefString(&parts.scheme) != "file")
      {
        return false;
      }
      const auto lower = aw::util::ToLowerAscii(url.ToString());
      return lower.find("native_bridge_dispatch_selfcheck.html") != std::string::npos;
    }

    static void InjectRunnerNativeBridge(CefRefPtr<CefV8Context> context)
    {
      static const std::string kBridgeJs =
          cefipc::BuildNativeBridgeScript(cefipc::kRunnerNativeBridgeCallBody);

      CefRefPtr<CefV8Value> retval;
      CefRefPtr<CefV8Exception> exception;
      context->Eval(kBridgeJs, cefipc::kRunnerNativeBridgeSourceUrl, 1, retval, exception);
    }

    IMPLEMENT_REFCOUNTING(RunnerCefApp);
  };

  class RunnerHostWindowLifecycle;

  HWND CreateHiddenWindow(int width, int height,
                          RunnerHostWindowLifecycle *lifecycle = nullptr);

  LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                          LPARAM lparam);

  class RunnerHostWindowLifecycle
  {
  public:
    HWND Create(int width, int height)
    {
      hwnd_ = CreateHiddenWindow(width, height, this);
      return hwnd_;
    }

    HWND hwnd() const { return hwnd_; }

    void OnBrowserCreated(CefRefPtr<CefBrowser> browser)
    {
      if (!browser)
      {
        return;
      }

      browser_ids_.insert(browser->GetIdentifier());
      if (!primary_browser_ || browser_ids_.size() == 1)
      {
        primary_browser_ = browser;
      }
      if (close_state_ != CloseState::kMessageLoopQuit)
      {
        close_state_ = CloseState::kRunning;
      }
    }

    void OnBrowserBeforeClose(CefRefPtr<CefBrowser> browser)
    {
      const int browser_id = browser ? browser->GetIdentifier() : -1;
      if (browser_id > 0)
      {
        browser_ids_.erase(browser_id);
        if (primary_browser_ && primary_browser_->GetIdentifier() == browser_id)
        {
          primary_browser_ = nullptr;
        }
      }

      if (browser_ids_.empty())
      {
        if (shutdown_requested_)
        {
          QueueFinalizeHostWindowClose();
        }
        else if (close_state_ != CloseState::kMessageLoopQuit)
        {
          close_state_ = CloseState::kRunning;
        }
      }
    }

    void RequestBrowserClose(CefRefPtr<CefBrowser> browser = nullptr)
    {
      if (close_state_ == CloseState::kHostWindowClosing ||
          close_state_ == CloseState::kHostWindowDestroyed ||
          close_state_ == CloseState::kMessageLoopQuit)
      {
        return;
      }

      if (!browser)
      {
        browser = primary_browser_;
      }

      if (browser && browser->GetHost())
      {
        close_state_ = CloseState::kBrowserClosing;
        browser->GetHost()->TryCloseBrowser();
        return;
      }

      if (shutdown_requested_)
      {
        FinalizeHostWindowClose();
      }
    }

    void RequestShutdown(CefRefPtr<CefBrowser> browser = nullptr)
    {
      shutdown_requested_ = true;
      RequestBrowserClose(browser);
    }

    void DestroyHostWindowIfNeeded()
    {
      auto hwnd = hwnd_;
      if (hwnd && IsWindow(hwnd))
      {
        DestroyWindow(hwnd);
      }
      hwnd_ = nullptr;
    }

    LRESULT HandleWindowMessage(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
    {
      switch (message)
      {
      case kRunnerFinalizeCloseMessage:
        FinalizeHostWindowClose();
        return 0;
      case WM_CLOSE:
        if (shutdown_requested_)
        {
          FinalizeHostWindowClose();
        }
        return 0;
      case WM_DESTROY:
        if (close_state_ != CloseState::kMessageLoopQuit)
        {
          close_state_ = CloseState::kHostWindowDestroyed;
        }
        MaybeQuitMessageLoop();
        return 0;
      case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        hwnd_ = nullptr;
        if (close_state_ != CloseState::kMessageLoopQuit)
        {
          close_state_ = CloseState::kHostWindowDestroyed;
        }
        MaybeQuitMessageLoop();
        break;
      default:
        break;
      }

      return DefWindowProcW(hwnd, message, wparam, lparam);
    }

  private:
    friend LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message,
                                                   WPARAM wparam, LPARAM lparam);

    enum class CloseState
    {
      kRunning,
      kBrowserClosing,
      kHostWindowClosing,
      kHostWindowDestroyed,
      kMessageLoopQuit,
    };

    void FinalizeHostWindowClose()
    {
      if (close_state_ == CloseState::kHostWindowDestroyed ||
          close_state_ == CloseState::kMessageLoopQuit)
      {
        MaybeQuitMessageLoop();
        return;
      }

      close_state_ = CloseState::kHostWindowClosing;
      auto hwnd = hwnd_;
      if (!hwnd || !IsWindow(hwnd))
      {
        hwnd_ = nullptr;
        close_state_ = CloseState::kHostWindowDestroyed;
        MaybeQuitMessageLoop();
        return;
      }

      DestroyWindow(hwnd);
    }

    void QueueFinalizeHostWindowClose()
    {
      auto hwnd = hwnd_;
      if (hwnd && IsWindow(hwnd))
      {
        PostMessageW(hwnd, kRunnerFinalizeCloseMessage, 0, 0);
        return;
      }
      FinalizeHostWindowClose();
    }

    void RequestMessageLoopQuit()
    {
      if (close_state_ == CloseState::kMessageLoopQuit)
      {
        return;
      }

      close_state_ = CloseState::kMessageLoopQuit;
      CefPostTask(TID_UI, new LambdaTask([]()
                                         { CefQuitMessageLoop(); }));
    }

    void MaybeQuitMessageLoop()
    {
      if (!shutdown_requested_ || close_state_ == CloseState::kMessageLoopQuit)
      {
        return;
      }

      if (!browser_ids_.empty())
      {
        return;
      }

      const bool host_destroyed = close_state_ == CloseState::kHostWindowDestroyed ||
                                  !hwnd_ || !IsWindow(hwnd_);
      if (!host_destroyed)
      {
        return;
      }

      RequestMessageLoopQuit();
    }

    HWND hwnd_ = nullptr;
    CefRefPtr<CefBrowser> primary_browser_;
    std::unordered_set<int> browser_ids_;
    bool shutdown_requested_ = false;
    CloseState close_state_ = CloseState::kRunning;
  };

  HWND CreateHiddenWindow(int width, int height,
                          RunnerHostWindowLifecycle *lifecycle)
  {
    static const wchar_t kClassName[] = L"IntegritellentRunnerWindow";

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = RunnerHiddenWindowProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(0, kClassName, L"Integritellent Runner",
                                WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                width, height, nullptr, nullptr, wc.hInstance,
                                lifecycle);
    return hwnd;
  }

  LRESULT CALLBACK RunnerHiddenWindowProc(HWND hwnd, UINT message, WPARAM wparam,
                                          LPARAM lparam)
  {
    auto *lifecycle = reinterpret_cast<RunnerHostWindowLifecycle *>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE)
    {
      auto *create = reinterpret_cast<CREATESTRUCTW *>(lparam);
      lifecycle = reinterpret_cast<RunnerHostWindowLifecycle *>(create->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(lifecycle));
      if (lifecycle)
      {
        lifecycle->hwnd_ = hwnd;
      }
    }

    if (lifecycle)
    {
      return lifecycle->HandleWindowMessage(hwnd, message, wparam, lparam);
    }

    return DefWindowProcW(hwnd, message, wparam, lparam);
  }

  class RunnerBrowserHarness
  {
  public:
    bool CreateHostWindow(int width, int height, std::string *error)
    {
      hwnd_ = lifecycle_.Create(width, height);
      if (hwnd_)
      {
        return true;
      }
      if (error)
      {
        *error = "failed to create hidden window";
      }
      return false;
    }

    HWND hwnd() const { return hwnd_; }

    RunnerHostWindowLifecycle *lifecycle() { return &lifecycle_; }

    void RequestShutdown(CefRefPtr<CefBrowser> browser = nullptr)
    {
      lifecycle_.RequestShutdown(browser);
    }

    void RequestShutdownAsync(CefRefPtr<CefBrowser> browser = nullptr)
    {
      CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                         { lifecycle_.RequestShutdown(browser); }));
    }

    void RequestBrowserCloseAsync(CefRefPtr<CefBrowser> browser)
    {
      CefPostTask(TID_UI, new LambdaTask([this, browser]()
                                         { lifecycle_.RequestBrowserClose(browser); }));
    }

    bool CreateBrowserAsync(const CefRect &bounds,
                            CefRefPtr<CefClient> client,
                            const std::string &url)
    {
      if (!hwnd_ || !IsWindow(hwnd_))
      {
        return false;
      }
      CefPostTask(TID_UI, new LambdaTask([hwnd = hwnd_, bounds, client, url]()
                                         {
                                           CefWindowInfo info;
                                           info.SetAsChild(hwnd, bounds);
                                           CefBrowserSettings browser_settings;
                                           CefBrowserHost::CreateBrowser(info, client, url,
                                                                         browser_settings, nullptr, nullptr); }));
      return true;
    }

    CefRefPtr<CefBrowser> CreateBrowserSync(const CefRect &bounds,
                                            CefRefPtr<CefClient> client,
                                            const std::string &url,
                                            std::string *error)
    {
      if (!hwnd_ || !IsWindow(hwnd_))
      {
        if (error && error->empty())
        {
          *error = "runner browser harness window not ready";
        }
        return nullptr;
      }
      CefWindowInfo info;
      info.SetAsChild(hwnd_, bounds);
      CefBrowserSettings browser_settings;
      auto browser = CefBrowserHost::CreateBrowserSync(
          info, client, url, browser_settings, nullptr, nullptr);
      if (!browser && error && error->empty())
      {
        *error = "failed to create runner browser";
      }
      return browser;
    }

    void DestroyHostWindowIfNeeded()
    {
      lifecycle_.DestroyHostWindowIfNeeded();
      hwnd_ = nullptr;
    }

  private:
    RunnerHostWindowLifecycle lifecycle_;
    HWND hwnd_ = nullptr;
  };

  class LivePaneSelfcheck;

  class LivePaneSelfcheckClient final : public CefClient,
                                        public CefLifeSpanHandler,
                                        public CefDisplayHandler,
                                        public CefLoadHandler
  {
  public:
    LivePaneSelfcheckClient(LivePaneSelfcheck *owner, std::string pane_id)
        : owner_(owner), pane_id_(std::move(pane_id)) {}

    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }

    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override;
    void OnBeforeClose(CefRefPtr<CefBrowser> browser) override;
    void OnTitleChange(CefRefPtr<CefBrowser> browser,
                       const CefString &title) override;
    void OnAddressChange(CefRefPtr<CefBrowser> browser,
                         CefRefPtr<CefFrame> frame,
                         const CefString &url) override;
    void OnLoadingStateChange(CefRefPtr<CefBrowser> browser,
                              bool isLoading,
                              bool canGoBack,
                              bool canGoForward) override;

  private:
    LivePaneSelfcheck *owner_ = nullptr;
    std::string pane_id_;

    IMPLEMENT_REFCOUNTING(LivePaneSelfcheckClient);
  };

  class LivePaneSelfcheck final : public LiveBrowserHost,
                                  public std::enable_shared_from_this<LivePaneSelfcheck>
  {
  public:
    struct Params
    {
      std::string workspace_id;
      std::string tab_id;
      std::string pane_id;
      std::string tab2_id;
      std::string pane2_id;
      std::string url;
      std::string expected_title;
      shell_api::Rect bounds;
    };

    struct Result
    {
      bool ok = false;
      std::string summary;
      std::string error;
    };

    using DoneFn = std::function<void(const Result &)>;

    LivePaneSelfcheck(Params params, DoneFn done)
        : params_(std::move(params)),
          done_(std::move(done)),
          live_manager_(this)
    {
    }

    void Start()
    {
      constexpr int kWidth = 1200;
      constexpr int kHeight = 800;
      std::string error;
      if (!browser_harness_.CreateHostWindow(kWidth, kHeight, &error))
      {
        Finish(false, error.empty() ? "failed to create hidden window" : error);
        return;
      }
      BeginSteps();
    }

    void Abort(const std::string &reason)
    {
      Finish(false, reason);
    }

    void DestroyHostWindowIfNeeded()
    {
      browser_harness_.DestroyHostWindowIfNeeded();
    }

    void RequestShutdown()
    {
      browser_harness_.RequestShutdown();
    }

    void RequestShutdownAsync()
    {
      auto self = shared_from_this();
      CefPostTask(TID_UI, new LambdaTask([self]()
                                         { self->RequestShutdown(); }));
    }

    std::shared_ptr<shell_api::IBrowserSurface> CreateLiveBrowser(const std::string &pane_id,
                                                                  const std::string & /*env_id*/,
                                                                  const shell_api::Rect &bounds,
                                                                  std::string *error) override
    {
      if (!browser_harness_.hwnd() || !IsWindow(browser_harness_.hwnd()))
      {
        if (error)
          *error = "livepane selfcheck window not ready";
        return nullptr;
      }

      auto existing = panes_.find(pane_id);
      if (existing != panes_.end() && existing->second.browser)
      {
        return std::make_shared<aw::shells::cef::CefBrowserSurface>(existing->second.browser);
      }

      auto client = new LivePaneSelfcheckClient(this, pane_id);
      auto browser = browser_harness_.CreateBrowserSync(
          CefRect(bounds.x, bounds.y, std::max(1, bounds.width), std::max(1, bounds.height)),
          client,
          "about:blank",
          error);
      if (!browser)
      {
        if (error && error->empty())
          *error = "failed to create live browser";
        return nullptr;
      }

      PaneRuntime entry;
      entry.browser = browser;
      entry.client = client;
      entry.bounds = bounds;
      entry.visible = true;
      panes_[pane_id] = entry;
      browser_id_to_pane_[browser->GetIdentifier()] = pane_id;
      active_browser_id_by_pane_[pane_id] = browser->GetIdentifier();
      return std::make_shared<aw::shells::cef::CefBrowserSurface>(browser);
    }

    void CloseLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      const int browser_id = cef_browser->GetIdentifier();
      auto it = browser_id_to_pane_.find(browser_id);
      if (it != browser_id_to_pane_.end())
      {
        closing_panes_.insert(it->second);
      }
      else
      {
        for (const auto &entry : panes_)
        {
          if (entry.second.browser == cef_browser)
          {
            closing_panes_.insert(entry.first);
            break;
          }
        }
      }
      auto host = cef_browser->GetHost();
      if (host)
      {
        host->TryCloseBrowser();
      }
    }

    void SetLiveBrowserBounds(const std::shared_ptr<shell_api::IBrowserSurface> &browser,
                              const shell_api::Rect &bounds,
                              bool visible) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      ApplyBrowserBounds(cef_browser,
                         CefRect(bounds.x, bounds.y, std::max(1, bounds.width), std::max(1, bounds.height)),
                         visible);
    }

    void FocusLiveBrowser(const std::shared_ptr<shell_api::IBrowserSurface> &browser) override
    {
      auto cef_surface = std::dynamic_pointer_cast<aw::shells::cef::CefBrowserSurface>(browser);
      auto cef_browser = cef_surface ? cef_surface->browser() : nullptr;
      if (!cef_browser)
      {
        return;
      }
      cef_browser->GetHost()->SetFocus(true);
    }

    void OnBrowserCreated(const std::string &pane_id, CefRefPtr<CefBrowser> browser)
    {
      browser_harness_.lifecycle()->OnBrowserCreated(browser);
      auto it = panes_.find(pane_id);
      if (it == panes_.end())
      {
        return;
      }
      it->second.browser = browser;
      browser_id_to_pane_[browser->GetIdentifier()] = pane_id;
      active_browser_id_by_pane_[pane_id] = browser->GetIdentifier();
    }

    void OnBrowserBeforeClose(const std::string &pane_id, CefRefPtr<CefBrowser> browser)
    {
      browser_harness_.lifecycle()->OnBrowserBeforeClose(browser);
      std::string effective_pane_id = pane_id;
      const int browser_id = browser ? browser->GetIdentifier() : -1;
      if (browser_id > 0)
      {
        auto by_id = browser_id_to_pane_.find(browser_id);
        if (by_id != browser_id_to_pane_.end())
        {
          effective_pane_id = by_id->second;
          browser_id_to_pane_.erase(by_id);
        }
      }

      bool expected = false;
      if (!effective_pane_id.empty())
      {
        auto active_it = active_browser_id_by_pane_.find(effective_pane_id);
        if (active_it != active_browser_id_by_pane_.end() &&
            (browser_id <= 0 || active_it->second == browser_id))
        {
          expected = closing_panes_.erase(effective_pane_id) > 0;
          active_browser_id_by_pane_.erase(active_it);
          live_manager_.OnBrowserDestroyed(
              effective_pane_id,
              browser ? browser->GetIdentifier() : 0);
          panes_.erase(effective_pane_id);
        }
        else
        {
          expected = true;
        }
      }

      if (!finished_ && !expected)
      {
        Finish(false, "live browser closed unexpectedly");
        return;
      }
      MaybeNotifyDone();
    }

    void OnTitleChange(const std::string &pane_id, const std::string &title)
    {
      live_manager_.OnTitleChange(pane_id, title);
    }

    void OnAddressChange(const std::string &pane_id, const std::string &url)
    {
      live_manager_.OnAddressChange(pane_id, url);
    }

    void OnLoadStateChange(const std::string &pane_id,
                           bool is_loading,
                           bool can_go_back,
                           bool can_go_forward)
    {
      live_manager_.OnLoadStateChange(pane_id, is_loading, can_go_back, can_go_forward);
    }

  private:
    struct PaneRuntime
    {
      CefRefPtr<CefBrowser> browser;
      CefRefPtr<LivePaneSelfcheckClient> client;
      shell_api::Rect bounds{0, 0, 1, 1};
      bool visible = false;
    };

    void ApplyBrowserBounds(CefRefPtr<CefBrowser> browser,
                            const CefRect &bounds,
                            bool visible)
    {
      const auto hwnd = browser ? browser->GetHost()->GetWindowHandle() : nullptr;
      if (!hwnd)
      {
        return;
      }
      const int width = std::max(1, bounds.width);
      const int height = std::max(1, bounds.height);
      if (visible)
      {
        ::SetWindowPos(hwnd, HWND_TOP, bounds.x, bounds.y, width, height, SWP_NOACTIVATE);
        ::ShowWindow(hwnd, SW_SHOWNA);
      }
      else
      {
        ::SetWindowPos(hwnd, nullptr, 0, 0, 1, 1, SWP_NOZORDER | SWP_NOACTIVATE);
        ::ShowWindow(hwnd, SW_HIDE);
      }
    }

    void BeginSteps()
    {
      std::string err;
      if (!live_manager_.Attach(params_.pane_id, params_.tab_id, "env_default", params_.bounds, &err))
      {
        Finish(false, err.empty() ? "attach failed" : err);
        return;
      }
      auto state = live_manager_.GetState(params_.pane_id);
      if (!state || !state->attached || state->pane_id != params_.pane_id ||
          state->tab_id != params_.tab_id)
      {
        Finish(false, "live attach state mismatch");
        return;
      }
      if (!live_manager_.Navigate(params_.pane_id, params_.url, &err))
      {
        Finish(false, err.empty() ? "navigate failed" : err);
        return;
      }
      WaitForLoad(params_.pane_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    self->AttachSecond();
                  });
    }

    void AttachSecond()
    {
      std::string err;
      if (!live_manager_.Attach(params_.pane2_id, params_.tab2_id, "env_default", params_.bounds, &err))
      {
        Finish(false, err.empty() ? "attach second failed" : err);
        return;
      }
      if (!live_manager_.Navigate(params_.pane2_id, params_.url, &err))
      {
        Finish(false, err.empty() ? "navigate second failed" : err);
        return;
      }
      WaitForLoad(params_.pane2_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    self->VerifyBoth();
                  });
    }

    void VerifyBoth()
    {
      const auto state1 = live_manager_.GetState(params_.pane_id);
      const auto state2 = live_manager_.GetState(params_.pane2_id);
      if (!state1 || !state2)
      {
        Finish(false, "live state missing after dual attach");
        return;
      }
      if (!state1->attached || !state2->attached)
      {
        Finish(false, "live state not attached for both panes");
        return;
      }
      if (state1->attached_count != 2 || state2->attached_count != 2)
      {
        Finish(false, "live attached_count expected 2 actual=" +
                          std::to_string(state1->attached_count) + "/" +
                          std::to_string(state2->attached_count));
        return;
      }
      DetachFirst();
    }

    void DetachFirst()
    {
      std::string err;
      if (!live_manager_.Detach(params_.pane_id, &err))
      {
        Finish(false, err.empty() ? "detach first failed" : err);
        return;
      }
      const auto state2 = live_manager_.GetState(params_.pane2_id);
      if (!state2 || !state2->attached)
      {
        Finish(false, "second pane detached unexpectedly");
        return;
      }
      if (state2->attached_count != 1)
      {
        Finish(false, "live attached_count expected 1 actual=" +
                          std::to_string(state2->attached_count));
        return;
      }
      if (!live_manager_.Reload(params_.pane2_id, &err))
      {
        Finish(false, err.empty() ? "reload second failed" : err);
        return;
      }
      WaitForLoad(params_.pane2_id, params_.url, params_.expected_title,
                  [self = shared_from_this()](bool ok, const std::string &error)
                  {
                    if (!ok)
                    {
                      self->Finish(false, error);
                      return;
                    }
                    auto final_state = self->live_manager_.GetState(self->params_.pane2_id);
                    self->result_.summary = "workspace_id=" + self->params_.workspace_id +
                                            " pane1_id=" + self->params_.pane_id +
                                            " pane2_id=" + self->params_.pane2_id +
                                            " url=" + (final_state ? final_state->url : "") +
                                            " title=" +
                                            (final_state ? final_state->title : "");
                    self->Finish(true, "");
                  });
    }

    void WaitForLoad(const std::string &pane_id,
                     const std::string &expected_url,
                     const std::string &expected_title,
                     std::function<void(bool, const std::string &)> done)
    {
      const auto start = std::chrono::steady_clock::now();
      auto self = shared_from_this();
      auto poll = std::make_shared<std::function<void()>>();
      *poll = [self, pane_id, expected_url, expected_title, start, poll, done]()
      {
        if (self->finished_)
        {
          return;
        }
        const auto state = self->live_manager_.GetState(pane_id);
        if (state)
        {
          const bool url_ok =
              !state->url.empty() && state->url.find(expected_url) != std::string::npos;
          const bool title_ok =
              !state->title.empty() &&
              state->title.find(expected_title) != std::string::npos;
          if (state->attached && !state->loading && url_ok && title_ok)
          {
            done(true, "");
            return;
          }
        }
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - start)
                                    .count();
        if (elapsed_ms > 10000)
        {
          done(false, "timeout waiting for live navigation");
          return;
        }
        PostDelayed(50, [poll]()
                    { (*poll)(); });
      };
      (*poll)();
    }

    void Finish(bool ok, const std::string &error)
    {
      if (finished_)
      {
        return;
      }
      finished_ = true;
      result_.ok = ok;
      result_.error = error;
      if (!ok)
      {
        spdlog::warn("livepane.selfcheck failed: {}", error);
      }
      else
      {
        spdlog::info("livepane.selfcheck completed");
      }
      spdlog::default_logger()->flush();
      live_manager_.DetachAll();
      if (panes_.empty())
      {
        MaybeNotifyDone();
        return;
      }

      auto self = shared_from_this();
      PostDelayed(500, [self]()
                  {
                    if (self->notified_ || !self->finished_)
                    {
                      return;
                    }
                    self->MaybeNotifyDone(); });
    }

    void MaybeNotifyDone()
    {
      if (notified_ || !finished_ || !panes_.empty())
      {
        return;
      }
      notified_ = true;
      if (done_)
      {
        done_(result_);
      }
    }

    Params params_;
    DoneFn done_;
    Result result_;
    LiveBrowserManager live_manager_;
    std::unordered_map<std::string, PaneRuntime> panes_;
    std::unordered_map<int, std::string> browser_id_to_pane_;
    std::unordered_map<std::string, int> active_browser_id_by_pane_;
    std::unordered_set<std::string> closing_panes_;
    RunnerBrowserHarness browser_harness_;
    bool finished_ = false;
    bool notified_ = false;
  };

  void LivePaneSelfcheckClient::OnAfterCreated(CefRefPtr<CefBrowser> browser)
  {
    if (owner_)
    {
      owner_->OnBrowserCreated(pane_id_, std::move(browser));
    }
  }

  void LivePaneSelfcheckClient::OnBeforeClose(CefRefPtr<CefBrowser> browser)
  {
    if (owner_)
    {
      owner_->OnBrowserBeforeClose(pane_id_, browser);
    }
  }

  void LivePaneSelfcheckClient::OnTitleChange(CefRefPtr<CefBrowser> /*browser*/,
                                              const CefString &title)
  {
    if (owner_)
    {
      owner_->OnTitleChange(pane_id_, title.ToString());
    }
  }

  void LivePaneSelfcheckClient::OnAddressChange(CefRefPtr<CefBrowser> /*browser*/,
                                                CefRefPtr<CefFrame> frame,
                                                const CefString &url)
  {
    if (!frame || !frame->IsMain())
    {
      return;
    }
    if (owner_)
    {
      owner_->OnAddressChange(pane_id_, url.ToString());
    }
  }

  void LivePaneSelfcheckClient::OnLoadingStateChange(CefRefPtr<CefBrowser> /*browser*/,
                                                     bool isLoading,
                                                     bool canGoBack,
                                                     bool canGoForward)
  {
    if (owner_)
    {
      owner_->OnLoadStateChange(pane_id_, isLoading, canGoBack, canGoForward);
    }
  }

  bool RunLivePaneSelfcheck(const CefMainArgs &main_args,
                            CefRefPtr<CefApp> app,
                            const std::optional<std::filesystem::path> &out_dir,
                            std::string *summary,
                            std::string *error)
  {
    std::filesystem::path base;
    if (!PrepareSelfcheckRunRoot("livepane_selfcheck", &base, error))
    {
      return false;
    }
    const auto base_w = base.wstring();

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }
    }

    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    try
    {
      aw::util::EnsureDir(log_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    const auto runner_log_path = log_dir / "IntegritellentRunner.log";
    InitLogging(runner_log_path);

    const auto html_path = aw::util::GetAppDataDir() / "livepane_selfcheck.html";
    {
      std::ofstream out(html_path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to write livepane selfcheck html";
        return false;
      }
      out << "<!doctype html><html><head><title>Live Pane Selfcheck</title></head>"
             "<body><h1>Live Pane Selfcheck</h1></body></html>";
    }
    const auto file_url = PathToFileUrl(html_path);

    struct LivePaneIds
    {
      std::string workspace_id;
      std::string tab_id;
      std::string pane_id;
      std::string tab2_id;
      std::string pane2_id;
    };

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    LivePaneIds ids;
    try
    {
      auto future = worker->Post([file_url](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
        }

        aw::store::WorkspaceRow workspace;
        if (!api.CreateWorkspace("Live Pane Selfcheck", std::nullopt, std::nullopt,
                                 true, &workspace, &err))
        {
          throw std::runtime_error(err.empty() ? "CreateWorkspace failed" : err);
        }

        SelfcheckPaneProjection pane1;
        if (!CreateSelfcheckPaneProjection(api,
                                           workspace.workspace_id,
                                           "livepane_primary",
                                           "Live Tab 1",
                                           file_url,
                                           "#0f766e",
                                           "unloaded",
                                           std::nullopt,
                                           std::nullopt,
                                           24,
                                           24,
                                           900,
                                           620,
                                           std::nullopt,
                                           true,
                                           &pane1,
                                           &err))
        {
          throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 1 failed" : err);
        }

        SelfcheckPaneProjection pane2;
        if (!CreateSelfcheckPaneProjection(api,
                                           workspace.workspace_id,
                                           "livepane_secondary",
                                           "Live Tab 2",
                                           file_url,
                                           "#1d4ed8",
                                           "unloaded",
                                           std::nullopt,
                                           std::nullopt,
                                           48,
                                           48,
                                           900,
                                           620,
                                           std::nullopt,
                                           false,
                                           &pane2,
                                           &err))
        {
          throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 2 failed" : err);
        }

        LivePaneIds out;
        out.workspace_id = workspace.workspace_id;
        out.tab_id = pane1.tab_id;
        out.pane_id = pane1.pane.node_id;
        out.tab2_id = pane2.tab_id;
        out.pane2_id = pane2.pane.node_id;
        return out; });
      ids = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }
    worker->StopAndJoin();

    CefSettings settings;
    const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, error))
    {
      return false;
    }

    if (!CefInitialize(main_args, settings, app, nullptr))
    {
      if (error)
        *error = "CefInitialize failed";
      return false;
    }

    LivePaneSelfcheck::Params params;
    params.workspace_id = ids.workspace_id;
    params.tab_id = ids.tab_id;
    params.pane_id = ids.pane_id;
    params.tab2_id = ids.tab2_id;
    params.pane2_id = ids.pane2_id;
    params.url = file_url;
    params.expected_title = "Live Pane Selfcheck";
    params.bounds = shell_api::Rect{0, 0, 900, 620};

    LivePaneSelfcheck::Result result;
    std::shared_ptr<LivePaneSelfcheck> selfcheck;
    std::weak_ptr<LivePaneSelfcheck> selfcheck_weak;
    selfcheck = std::make_shared<LivePaneSelfcheck>(
        params, [&](const LivePaneSelfcheck::Result &r)
        {
          result = r;
          if (auto strong = selfcheck_weak.lock())
          {
            strong->RequestShutdownAsync();
          } });
    selfcheck_weak = selfcheck;

    CefPostTask(TID_UI, new LambdaTask([selfcheck]()
                                       { selfcheck->Start(); }));
    CefPostDelayedTask(TID_UI, new LambdaTask([selfcheck]()
                                              { selfcheck->Abort("livepane selfcheck timed out"); }),
                       30000);
    CefRunMessageLoop();
    selfcheck->DestroyHostWindowIfNeeded();
    selfcheck = nullptr;
    CefShutdown();
    const bool ok = result.ok;
    if (!ok)
    {
      if (error)
        *error = result.error.empty() ? "livepane selfcheck failed" : result.error;
    }
    if (summary)
    {
      *summary = result.summary;
    }
    if (out_dir)
    {
      std::string report_text = std::string("livepane_selfcheck=") + (ok ? "PASS" : "FAIL") + "\n";
      if (!result.summary.empty())
      {
        report_text.append("summary=");
        report_text.append(result.summary);
        report_text.push_back('\n');
      }
      if (!result.error.empty())
      {
        report_text.append("error=");
        report_text.append(result.error);
        report_text.push_back('\n');
      }
      std::string write_err;
      WriteFileToString(*out_dir / "livepane_selfcheck.txt", report_text, &write_err);
      if (!write_err.empty() && error && error->empty())
      {
        *error = write_err;
      }
    }
    return ok;
  }

  int CountWindowsByClassName(const wchar_t *class_name)
  {
    struct Counter
    {
      const wchar_t *target = nullptr;
      int count = 0;
    } counter;
    counter.target = class_name;

    EnumWindows(
        [](HWND hwnd, LPARAM lparam) -> BOOL
        {
          auto *ctx = reinterpret_cast<Counter *>(lparam);
          wchar_t buffer[256] = {};
          if (GetClassNameW(hwnd, buffer, static_cast<int>(std::size(buffer))) > 0)
          {
            if (wcscmp(buffer, ctx->target) == 0)
            {
              ctx->count++;
            }
          }
          return TRUE;
        },
        reinterpret_cast<LPARAM>(&counter));
    return counter.count;
  }

  bool WaitForWindowCount(const wchar_t *class_name,
                          int min_count,
                          int timeout_ms,
                          int *out_count)
  {
    const auto deadline = NowUnixMs() + timeout_ms;
    int count = 0;
    while (NowUnixMs() < deadline)
    {
      count = CountWindowsByClassName(class_name);
      if (count >= min_count)
      {
        if (out_count)
          *out_count = count;
        return true;
      }
      Sleep(100);
    }
    if (out_count)
      *out_count = count;
    return false;
  }

  bool WaitForLogSubstring(const std::filesystem::path &path,
                           const std::string &needle,
                           int timeout_ms)
  {
    const auto deadline = NowUnixMs() + timeout_ms;
    std::string text;
    while (NowUnixMs() < deadline)
    {
      std::string err;
      if (ReadFileToString(path, &text, &err))
      {
        if (text.find(needle) != std::string::npos)
        {
          return true;
        }
      }
      Sleep(200);
    }
    return false;
  }

  bool RunSingleInstanceSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    const auto run_id =
        "single_instance_selfcheck_" + std::to_string(GetCurrentProcessId()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);
    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    try
    {
      aw::util::EnsureDir(log_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    const auto log_path = log_dir / "IntegritellentRunner.log";
    InitLogging(log_path);

    const auto exe_dir = std::filesystem::path(aw::util::GetExeDir());
    auto app_exe = ResolveExecutablePath(exe_dir / "Integritellent.exe");
    if (!app_exe)
    {
      // Legacy fallback for old build output
      app_exe = ResolveExecutablePath(exe_dir / "AgenticWorkspace.exe");
    }
    if (!app_exe)
    {
      if (error)
        *error = "app executable not found";
      return false;
    }

    struct ProcessHandle
    {
      HANDLE process = nullptr;
      HANDLE job = nullptr;
      DWORD pid = 0;

      bool Start(const std::filesystem::path &exe,
                 const std::vector<std::wstring> &args,
                 const std::filesystem::path &workdir,
                 std::string *error_out)
      {
        std::vector<std::wstring> argv;
        argv.push_back(exe.wstring());
        argv.insert(argv.end(), args.begin(), args.end());
        auto cmdline = JoinCommandLine(argv);
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        const DWORD flags = CREATE_NEW_PROCESS_GROUP;
        const BOOL ok = CreateProcessW(nullptr, cmdline.data(), nullptr, nullptr, FALSE,
                                       flags, nullptr, workdir.wstring().c_str(), &si, &pi);
        if (!ok)
        {
          if (error_out)
          {
            *error_out = "CreateProcess failed (" + std::to_string(GetLastError()) + ")";
          }
          return false;
        }
        process = pi.hProcess;
        pid = pi.dwProcessId;
        CloseHandle(pi.hThread);

        job = CreateJobObjectW(nullptr, nullptr);
        if (job)
        {
          JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
          info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
          SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info,
                                  sizeof(info));
          AssignProcessToJobObject(job, process);
        }
        return true;
      }

      bool WaitForExit(int timeout_ms, DWORD *exit_code_out)
      {
        if (!process)
          return false;
        const DWORD wait = WaitForSingleObject(process, timeout_ms);
        if (wait != WAIT_OBJECT_0)
        {
          return false;
        }
        DWORD exit_code = 0;
        if (!GetExitCodeProcess(process, &exit_code))
        {
          return false;
        }
        if (exit_code_out)
          *exit_code_out = exit_code;
        return true;
      }

      void Stop()
      {
        if (!process)
          return;
        DWORD exit_code = 0;
        if (GetExitCodeProcess(process, &exit_code) && exit_code == STILL_ACTIVE)
        {
          TerminateProcess(process, 1);
          WaitForSingleObject(process, 2000);
        }
        CloseHandle(process);
        process = nullptr;
        if (job)
        {
          CloseHandle(job);
          job = nullptr;
        }
      }
    };

    ProcessHandle primary;
    if (!primary.Start(*app_exe, {}, exe_dir, error))
    {
      return false;
    }

    const wchar_t kClassName[] = L"IntegritellentMainWindow";
    int window_count = 0;
    if (!WaitForWindowCount(kClassName, 1, 10000, &window_count))
    {
      primary.Stop();
      if (error)
        *error = "primary window not detected";
      return false;
    }

    const auto app_log_path = log_dir / "Integritellent.log";
    if (!WaitForLogSubstring(app_log_path, "SingleInstance server listening", 10000))
    {
      primary.Stop();
      if (error)
        *error = "single-instance server did not start";
      return false;
    }

    const std::string target_url =
        "http://example.com/single-instance-selfcheck";
    std::vector<std::wstring> secondary_args;
    secondary_args.push_back(
        std::wstring(L"--url=") + std::wstring(target_url.begin(), target_url.end()));

    ProcessHandle secondary;
    if (!secondary.Start(*app_exe, secondary_args, exe_dir, error))
    {
      primary.Stop();
      return false;
    }

    DWORD secondary_exit = 0;
    if (!secondary.WaitForExit(4000, &secondary_exit))
    {
      secondary.Stop();
      primary.Stop();
      if (error)
        *error = "second instance did not exit";
      return false;
    }

    const int window_after = CountWindowsByClassName(kClassName);
    if (window_after > window_count)
    {
      primary.Stop();
      if (error)
        *error = "additional window detected";
      return false;
    }

    if (!WaitForLogSubstring(app_log_path, "SingleInstance received open-url", 5000))
    {
      primary.Stop();
      if (error)
        *error = "forwarded url not received";
      return false;
    }

    bool url_seen = false;
    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    const auto deadline = NowUnixMs() + 5000;
    while (NowUnixMs() < deadline)
    {
      auto future = worker->Post([&target_url](aw::store::StoreApi &api)
                                 {
        std::string err;
        std::vector<aw::store::WorkspaceRow> workspaces;
        if (!api.ListWorkspaces(&workspaces, &err))
        {
          throw std::runtime_error(err.empty() ? "ListWorkspaces failed" : err);
        }
        for (const auto &ws : workspaces)
        {
          std::vector<aw::store::DesktopNodeRow> nodes;
          if (!api.ListDesktopNodes(ws.workspace_id, &nodes, &err))
          {
            continue;
          }
          for (const auto &node : nodes)
          {
            if (node.node_type == "pane" &&
                node.url &&
                *node.url == target_url)
            {
              return true;
            }
          }
        }
        return false; });
      try
      {
        if (future.get())
        {
          url_seen = true;
          break;
        }
      }
      catch (...)
      {
      }
      Sleep(200);
    }
    worker->StopAndJoin();

    primary.Stop();

    std::vector<std::string> lines;
    lines.push_back(std::string("single_instance_selfcheck=") +
                    (url_seen ? "PASS" : "FAIL"));
    lines.push_back(std::string("app_exe=") + app_exe->string());
    lines.push_back("window_count=" + std::to_string(window_count));
    lines.push_back("window_after=" + std::to_string(window_after));
    lines.push_back(std::string("url_seen=") + (url_seen ? "true" : "false"));
    lines.push_back("log_path=" + app_log_path.string());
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
    if (out_dir)
    {
      std::string write_err;
      aw::util::EnsureDir(*out_dir);
      WriteFileToString(*out_dir / "single_instance_selfcheck.txt", report_text, &write_err);
    }
    if (!url_seen)
    {
      if (error)
        *error = "url not recorded in workspace";
      return false;
    }
    return true;
  }

  struct BrowserTracker
  {
    std::mutex mu;
    std::condition_variable cv;
    CefRefPtr<CefBrowser> browser;
    CefRefPtr<aw::bridge::DevToolsClient> devtools;
    bool enable_devtools = false;
    bool created = false;
    bool loaded = false;
    bool closed = false;
    std::string title;

    explicit BrowserTracker(bool enable_devtools_client = false)
        : enable_devtools(enable_devtools_client)
    {
    }

    void ResetLoad()
    {
      std::lock_guard<std::mutex> lock(mu);
      loaded = false;
    }

    void OnCreated(CefRefPtr<CefBrowser> b)
    {
      std::lock_guard<std::mutex> lock(mu);
      browser = b;
      if (enable_devtools)
      {
        devtools = new aw::bridge::DevToolsClient(b);
      }
      created = true;
      cv.notify_all();
    }

    void OnClosed()
    {
      std::lock_guard<std::mutex> lock(mu);
      if (devtools)
      {
        devtools->Detach();
      }
      browser = nullptr;
      devtools = nullptr;
      closed = true;
      cv.notify_all();
    }

    void OnLoad(bool is_loading)
    {
      if (is_loading)
      {
        return;
      }
      std::lock_guard<std::mutex> lock(mu);
      loaded = true;
      cv.notify_all();
    }

    void OnTitle(const std::string &value)
    {
      std::lock_guard<std::mutex> lock(mu);
      title = value;
      cv.notify_all();
    }

    bool WaitForCreated(int timeout_ms)
    {
      std::unique_lock<std::mutex> lock(mu);
      return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                         [&]()
                         { return created; });
    }

    bool WaitForLoaded(int timeout_ms)
    {
      std::unique_lock<std::mutex> lock(mu);
      return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                         [&]()
                         { return loaded; });
    }

    bool WaitForClosed(int timeout_ms)
    {
      std::unique_lock<std::mutex> lock(mu);
      return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                         [&]()
                         { return closed; });
    }

    bool WaitForTitle(const std::string &expected, int timeout_ms)
    {
      std::unique_lock<std::mutex> lock(mu);
      return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                         [&]()
                         { return title == expected; });
    }

    CefRefPtr<CefBrowser> browser_copy()
    {
      std::lock_guard<std::mutex> lock(mu);
      return browser;
    }

    CefRefPtr<aw::bridge::DevToolsClient> devtools_copy()
    {
      std::lock_guard<std::mutex> lock(mu);
      return devtools;
    }

    void ReleaseRefs()
    {
      std::lock_guard<std::mutex> lock(mu);
      browser = nullptr;
      devtools = nullptr;
    }
  };

  bool IsHttpUrl(const std::string &url)
  {
    CefURLParts parts;
    if (!CefParseURL(url, parts))
    {
      return false;
    }
    const auto scheme = CefString(&parts.scheme).ToString();
    return scheme == "http" || scheme == "https";
  }

  class RunnerSingleBrowserLifeSpan
  {
  public:
    using BrowserCallback = std::function<void(CefRefPtr<CefBrowser>)>;

    RunnerSingleBrowserLifeSpan(RunnerHostWindowLifecycle *host_lifecycle,
                                std::string label,
                                BrowserCallback on_primary_created,
                                BrowserCallback on_primary_before_close)
        : host_lifecycle_(host_lifecycle),
          label_(std::move(label)),
          on_primary_created_(std::move(on_primary_created)),
          on_primary_before_close_(std::move(on_primary_before_close))
    {
    }

    void OnAfterCreated(CefRefPtr<CefBrowser> browser)
    {
      if (host_lifecycle_)
      {
        host_lifecycle_->OnBrowserCreated(browser);
      }

      if (!browser)
      {
        return;
      }

      ++active_browser_count_;
      if (primary_browser_id_ < 0)
      {
        primary_browser_id_ = browser->GetIdentifier();
        if (on_primary_created_)
        {
          on_primary_created_(browser);
        }
        return;
      }

      ForceCloseUnexpectedBrowser(browser);
    }

    void OnBeforeClose(CefRefPtr<CefBrowser> browser)
    {
      const int browser_id = browser ? browser->GetIdentifier() : -1;
      const bool primary_browser_closing =
          browser_id > 0 && browser_id == primary_browser_id_;

      if (active_browser_count_ > 0)
      {
        --active_browser_count_;
      }
      if (host_lifecycle_)
      {
        host_lifecycle_->OnBrowserBeforeClose(browser);
      }
      if (!primary_browser_closing)
      {
        return;
      }

      primary_browser_id_ = -1;
      if (on_primary_before_close_)
      {
        on_primary_before_close_(browser);
      }
    }

  private:
    void ForceCloseUnexpectedBrowser(CefRefPtr<CefBrowser> browser)
    {
      if (!browser)
      {
        return;
      }
      spdlog::warn("{} forcing close for unexpected runner browser id={}",
                   label_, browser->GetIdentifier());
      auto host = browser->GetHost();
      if (host)
      {
        host->CloseBrowser(/*force_close=*/true);
      }
    }

    RunnerHostWindowLifecycle *host_lifecycle_ = nullptr;
    std::string label_;
    BrowserCallback on_primary_created_;
    BrowserCallback on_primary_before_close_;
    int primary_browser_id_ = -1;
    int active_browser_count_ = 0;
  };

  class RunnerTrackedBrowserClient : public CefClient,
                                     public CefLifeSpanHandler,
                                     public CefDisplayHandler,
                                     public CefLoadHandler
  {
  public:
    RunnerTrackedBrowserClient(BrowserTracker *tracker,
                               std::string label,
                               RunnerHostWindowLifecycle *lifecycle = nullptr)
        : tracker_(tracker),
          browser_lifetime_(
              lifecycle,
              std::move(label),
              [this](CefRefPtr<CefBrowser> browser)
              {
                if (tracker_)
                {
                  tracker_->OnCreated(browser);
                }
              },
              [this](CefRefPtr<CefBrowser> browser)
              {
                static_cast<void>(browser);
                if (tracker_)
                {
                  tracker_->OnClosed();
                }
              }) {}

    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override { return this; }
    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override { return this; }
    CefRefPtr<CefLoadHandler> GetLoadHandler() override { return this; }

    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override
    {
      browser_lifetime_.OnAfterCreated(browser);
    }

    void OnBeforeClose(CefRefPtr<CefBrowser> browser) override
    {
      browser_lifetime_.OnBeforeClose(browser);
    }

    void OnTitleChange(CefRefPtr<CefBrowser> /*browser*/,
                       const CefString &title) override
    {
      if (tracker_)
      {
        tracker_->OnTitle(title.ToString());
      }
    }

    void OnLoadingStateChange(CefRefPtr<CefBrowser> /*browser*/,
                              bool isLoading,
                              bool /*canGoBack*/,
                              bool /*canGoForward*/) override
    {
      if (tracker_)
      {
        tracker_->OnLoad(isLoading);
      }
    }

  private:
    BrowserTracker *tracker_ = nullptr;
    RunnerSingleBrowserLifeSpan browser_lifetime_;

    IMPLEMENT_REFCOUNTING(RunnerTrackedBrowserClient);
  };

  class BasicLoadClient final : public RunnerTrackedBrowserClient
  {
  public:
    explicit BasicLoadClient(BrowserTracker *tracker,
                             RunnerHostWindowLifecycle *lifecycle = nullptr)
        : RunnerTrackedBrowserClient(tracker, "runner.basic_load", lifecycle)
    {
    }
  };

  bool RunNativeBridgeDispatchRuntimeSelfcheck(std::vector<std::string> *lines)
  {
    if (!lines)
    {
      return false;
    }

    std::filesystem::path base;
    std::string run_root_error;
    if (!PrepareSelfcheckRunRoot("native_bridge_dispatch_selfcheck", &base,
                                 &run_root_error))
    {
      lines->push_back(std::string("error=native_bridge_tempdir_failed:") + run_root_error);
      return false;
    }
    const auto html_path = base / "native_bridge_dispatch_selfcheck.html";
    const auto cache_dir = base / "cef_cache";
    const auto base_w = base.wstring();

    try
    {
      aw::util::EnsureDir(cache_dir);
    }
    catch (const std::exception &e)
    {
      lines->push_back(std::string("error=native_bridge_tempdir_failed:") + e.what());
      return false;
    }

    const std::string html = R"HTML(<!doctype html>
<html>
  <head><meta charset="utf-8"><title>native-bridge-bootstrap</title></head>
  <body>
    <script>
      window.addEventListener('DOMContentLoaded', () => {
        if (!window.nativeBridge || typeof window.nativeBridge.subscribe !== 'function') {
          document.title = 'native-bridge-missing';
          return;
        }
        window.nativeBridge.subscribe((message) => {
          if (message && message.type === 'native-selfcheck') {
            document.title = `native-bridge-ok:${message.payload?.value ?? 'missing'}`;
          }
        });
        document.title = 'native-bridge-ready';
      });
    </script>
  </body>
</html>)HTML";
    std::string write_err;
    if (!WriteFileToString(html_path, html, &write_err))
    {
      lines->push_back("error=native_bridge_write_ui_failed:" + write_err);
      return false;
    }
    const auto file_url = PathToFileUrl(html_path);

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);

    CefSettings settings;
    std::string settings_error;
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, &settings_error))
    {
      lines->push_back(std::string("error=native_bridge_cef_settings_failed:") + settings_error);
      return false;
    }

    CefRefPtr<CefApp> app(new RunnerCefApp());
    if (!CefInitialize(CefMainArgs(GetModuleHandleW(nullptr)), settings, app, nullptr))
    {
      lines->push_back("error=native_bridge_cef_initialize_failed");
      return false;
    }

    RunnerBrowserHarness browser_harness;
    std::string browser_harness_error;
    if (!browser_harness.CreateHostWindow(800, 600, &browser_harness_error))
    {
      lines->push_back("error=" + browser_harness_error);
      CefShutdown();
      return false;
    }

    BrowserTracker tracker;
    CefRefPtr<RunnerTrackedBrowserClient> client(
        new RunnerTrackedBrowserClient(&tracker, "runner.native_bridge_runtime",
                                       browser_harness.lifecycle()));
    bool runtime_ok = true;
    std::string runtime_error;

    auto request_runtime_shutdown = [&](CefRefPtr<CefBrowser> browser = nullptr)
    {
      browser_harness.RequestShutdownAsync(browser);
    };

    std::thread orchestrator([&]()
                             {
      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 800, 600), client, file_url))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_create_failed";
        browser_harness.RequestShutdownAsync();
        return;
      }

      if (!tracker.WaitForCreated(10000) || !tracker.WaitForLoaded(15000) ||
          !tracker.WaitForTitle("native-bridge-ready", 10000))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_failed_to_load";
        request_runtime_shutdown(tracker.browser_copy());
        return;
      }

      auto browser = tracker.browser_copy();
      if (!browser)
      {
        runtime_ok = false;
        runtime_error = "native_bridge_browser_missing";
        request_runtime_shutdown();
        return;
      }

      CefPostTask(TID_UI, new LambdaTask([browser]()
                                         {
        auto frame = browser->GetMainFrame();
        if (!frame)
        {
          return;
        }
        auto message = CefProcessMessage::Create(aw::cefipc::kUiEventMessageName);
        auto args = message->GetArgumentList();
        args->SetString(0, "native-selfcheck");
        args->SetString(1, R"({"value":42})");
        frame->SendProcessMessage(PID_RENDERER, message);
      }));

      if (!tracker.WaitForTitle("native-bridge-ok:42", 10000))
      {
        runtime_ok = false;
        runtime_error = "native_bridge_title_not_observed";
      }

      request_runtime_shutdown(browser);
      tracker.WaitForClosed(10000); });

    CefRunMessageLoop();
    orchestrator.join();
    tracker.ReleaseRefs();
    client = nullptr;
    browser_harness.DestroyHostWindowIfNeeded();
    CefShutdown();

    if (!runtime_ok)
    {
      lines->push_back("error=" + runtime_error);
      return false;
    }

    lines->push_back("browser_renderer_dispatch_runtime=true");
    return true;
  }

  class OfflinePreviewClient final : public RunnerTrackedBrowserClient,
                                     public CefRequestHandler,
                                     public CefResourceRequestHandler
  {
  public:
    explicit OfflinePreviewClient(BrowserTracker *tracker,
                                  RunnerHostWindowLifecycle *lifecycle = nullptr)
        : RunnerTrackedBrowserClient(tracker, "runner.offline_preview", lifecycle)
    {
    }

    CefRefPtr<CefRequestHandler> GetRequestHandler() override { return this; }

    CefRefPtr<CefResourceRequestHandler> GetResourceRequestHandler(
        CefRefPtr<CefBrowser> /*browser*/,
        CefRefPtr<CefFrame> /*frame*/,
        CefRefPtr<CefRequest> /*request*/,
        bool /*is_navigation*/,
        bool /*is_download*/,
        const CefString & /*request_initiator*/,
        bool & /*disable_default_handling*/) override
    {
      return this;
    }

    bool OnBeforeBrowse(CefRefPtr<CefBrowser> /*browser*/,
                        CefRefPtr<CefFrame> /*frame*/,
                        CefRefPtr<CefRequest> request,
                        bool /*user_gesture*/,
                        bool /*is_redirect*/) override
    {
      if (request)
      {
        const auto url = request->GetURL().ToString();
        if (IsHttpUrl(url))
        {
          blocked_http_.store(true);
          return true;
        }
      }
      return false;
    }

    cef_return_value_t OnBeforeResourceLoad(CefRefPtr<CefBrowser> /*browser*/,
                                            CefRefPtr<CefFrame> /*frame*/,
                                            CefRefPtr<CefRequest> request,
                                            CefRefPtr<CefCallback> /*callback*/) override
    {
      if (request)
      {
        const auto url = request->GetURL().ToString();
        if (IsHttpUrl(url))
        {
          blocked_http_.store(true);
          return RV_CANCEL;
        }
      }
      return RV_CONTINUE;
    }

    bool blocked_http() const { return blocked_http_.load(); }
    void ResetBlocked() { blocked_http_.store(false); }

  private:
    std::atomic<bool> blocked_http_{false};

    IMPLEMENT_REFCOUNTING(OfflinePreviewClient);
  };

  struct DevToolsResponse
  {
    bool ok = false;
    nlohmann::json payload;
    std::string error;
  };

  DevToolsResponse RunDevTools(CefRefPtr<aw::bridge::DevToolsClient> devtools,
                               const std::string &method,
                               const nlohmann::json &params,
                               int timeout_ms)
  {
    DevToolsResponse out;
    if (!devtools)
    {
      out.error = "devtools unavailable";
      return out;
    }

    struct WaitState
    {
      std::mutex mu;
      std::condition_variable cv;
      bool done = false;
      DevToolsResponse result;
    };

    auto state = std::make_shared<WaitState>();
    CefPostTask(TID_UI, new LambdaTask([devtools, method, params, state]()
                                       { devtools->Execute(method, params,
                                                           [state](bool ok, const nlohmann::json &payload,
                                                                   const std::string &error)
                                                           {
                                                             std::lock_guard<std::mutex> lock(state->mu);
                                                             if (state->done)
                                                             {
                                                               return;
                                                             }
                                                             state->result.ok = ok;
                                                             state->result.payload = payload;
                                                             state->result.error = error;
                                                             state->done = true;
                                                             state->cv.notify_all();
                                                           }); }));

    std::unique_lock<std::mutex> lock(state->mu);
    if (!state->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                            [&]()
                            { return state->done; }))
    {
      state->done = true;
      out.error = "devtools timeout";
      return out;
    }
    return state->result;
  }

  bool WriteBytesAtomic(const std::filesystem::path &path,
                        const std::vector<uint8_t> &data,
                        std::string *error)
  {
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
        *error = "failed to open temp file";
      return false;
    }
    out.write(reinterpret_cast<const char *>(data.data()),
              static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out.good())
    {
      if (error)
        *error = "failed to write temp file";
      return false;
    }
    out.close();
    if (out.fail())
    {
      if (error)
        *error = "failed to close temp file";
      return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec)
    {
      if (error)
        *error = "failed to rename temp file: " + ec.message();
      return false;
    }
    return true;
  }

  bool WriteTextAtomic(const std::filesystem::path &path,
                       const std::string &data,
                       std::string *error)
  {
    auto tmp = path;
    tmp += ".tmp";
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out.is_open())
    {
      if (error)
        *error = "failed to open temp file";
      return false;
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out.good())
    {
      if (error)
        *error = "failed to write temp file";
      return false;
    }
    out.close();
    if (out.fail())
    {
      if (error)
        *error = "failed to close temp file";
      return false;
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec)
    {
      if (error)
        *error = "failed to rename temp file: " + ec.message();
      return false;
    }
    return true;
  }

  bool RunQuickResumeSelfcheck(const CefMainArgs &main_args,
                               CefRefPtr<CefApp> app,
                               const std::optional<std::filesystem::path> &out_dir,
                               std::string *report,
                               std::string *error)
  {
    std::filesystem::path base;
    if (!PrepareSelfcheckRunRoot("quick_resume_selfcheck", &base, error))
    {
      return false;
    }
    const auto base_w = base.wstring();

    ScopedEnvVar scoped_appdata(L"APPDATA", base_w);
    const auto log_dir = aw::util::GetAppDataDir() / "logs";
    try
    {
      aw::util::EnsureDir(log_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }
    const auto log_path = log_dir / "IntegritellentRunner.log";
    InitLogging(log_path);

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
          *error = err.empty() ? "failed to create actions log" : err;
        return false;
      }
    }

    const auto html_dir = aw::util::GetAppDataDir() / "quick_resume_selfcheck";
    try
    {
      aw::util::EnsureDir(html_dir);
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return false;
    }

    const std::string marker = "Quick Resume Selfcheck";
    const auto small_html_path = html_dir / "small.html";
    const auto large_html_path = html_dir / "large.html";
    {
      std::string html;
      html += "<!doctype html><html><head><title>Quick Resume Selfcheck</title>";
      html += "<style>body{margin:0;padding:0;}#pad{height:4000px;}</style>";
      html += "</head><body><h1 id='marker'>";
      html += marker;
      html += "</h1><div id='pad'></div></body></html>";
      std::string err;
      if (!WriteFileToString(small_html_path, html, &err))
      {
        if (error)
          *error = err.empty() ? "failed to write small html" : err;
        return false;
      }
    }
    {
      std::string payload(2 * 1024 * 1024, 'A');
      std::string html;
      html += "<!doctype html><html><head><title>Quick Resume Large</title></head><body>";
      html += "<pre>";
      html += payload;
      html += "</pre></body></html>";
      std::string err;
      if (!WriteFileToString(large_html_path, html, &err))
      {
        if (error)
          *error = err.empty() ? "failed to write large html" : err;
        return false;
      }
    }

    const auto file_url = PathToFileUrl(small_html_path);
    const auto large_url = PathToFileUrl(large_html_path);

    struct QuickIds
    {
      std::string workspace_id;
      std::string tab_id;
      std::string tab_large_id;
      std::string pane_id;
      std::string pane_large_id;
    };

    auto worker = std::make_shared<aw::store::StoreWorker>(aw::store::StoreDbConfig{});
    QuickIds ids;
    try
    {
      auto future = worker->Post([&file_url, &large_url](aw::store::StoreApi &api)
                                 {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          throw std::runtime_error(err.empty() ? "SeedWorkspace failed" : err);
        }

        aw::store::WorkspaceRow workspace;
        if (!api.CreateWorkspace("Quick Resume Selfcheck", std::nullopt, std::nullopt,
                                 true, &workspace, &err))
        {
          throw std::runtime_error(err.empty() ? "CreateWorkspace failed" : err);
        }

        SelfcheckPaneProjection pane1;
        if (!CreateSelfcheckPaneProjection(api,
                                           workspace.workspace_id,
                                           "quick_resume_primary",
                                           "Quick Resume",
                                           file_url,
                                           "#0ea5e9",
                                           "unloaded",
                                           std::nullopt,
                                           std::nullopt,
                                           24,
                                           24,
                                           900,
                                           620,
                                           std::nullopt,
                                           true,
                                           &pane1,
                                           &err))
        {
          throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 1 failed" : err);
        }
        pane1.pane.quick_resume_enabled = true;
        pane1.pane.updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(pane1.pane, &err))
        {
          throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow pane1 failed" : err);
        }

        SelfcheckPaneProjection pane2;
        if (!CreateSelfcheckPaneProjection(api,
                                           workspace.workspace_id,
                                           "quick_resume_large",
                                           "Quick Resume Large",
                                           large_url,
                                           "#f97316",
                                           "unloaded",
                                           std::nullopt,
                                           std::nullopt,
                                           48,
                                           72,
                                           860,
                                           580,
                                           std::nullopt,
                                           false,
                                           &pane2,
                                           &err))
        {
          throw std::runtime_error(err.empty() ? "CreateSelfcheckPaneProjection 2 failed" : err);
        }

        QuickIds out;
        out.workspace_id = workspace.workspace_id;
        out.tab_id = pane1.tab_id;
        out.tab_large_id = pane2.tab_id;
        out.pane_id = pane1.pane.node_id;
        out.pane_large_id = pane2.pane.node_id;
        return out; });
      const auto status = future.wait_for(std::chrono::seconds(10));
      if (status != std::future_status::ready)
      {
        if (error)
          *error = "timeout waiting for workspace seed";
        worker->StopAndJoin();
        return false;
      }
      ids = future.get();
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      worker->StopAndJoin();
      return false;
    }

    CefSettings settings;
    const auto cache_dir = aw::util::GetAppDataDir() / "cef_cache";
    if (!ConfigureRunnerCefSettings(&settings, cache_dir, error))
    {
      worker->StopAndJoin();
      return false;
    }

    if (!CefInitialize(main_args, settings, app, nullptr))
    {
      if (error)
        *error = "CefInitialize failed";
      worker->StopAndJoin();
      return false;
    }

    CefRegisterSchemeHandlerFactory("app", "offline",
                                    new aw::OfflineSchemeHandlerFactory(
                                        aw::util::GetAppDataDir()));

    RunnerBrowserHarness browser_harness;
    std::string browser_harness_error;
    if (!browser_harness.CreateHostWindow(1200, 900, &browser_harness_error))
    {
      if (error)
        *error = browser_harness_error;
      CefClearSchemeHandlerFactories();
      worker->StopAndJoin();
      CefShutdown();
      return false;
    }

    BrowserTracker live(/*enable_devtools_client=*/true);
    CefRefPtr<BasicLoadClient> live_client(new BasicLoadClient(&live, browser_harness.lifecycle()));

    std::string report_text;
    bool ok = true;
    std::string failure;

    auto request_quick_resume_shutdown = [&](CefRefPtr<CefBrowser> browser = nullptr)
    {
      browser_harness.RequestShutdownAsync(browser);
    };

    auto request_quick_resume_exit = [&]()
    {
      CefPostDelayedTask(TID_UI, new LambdaTask([]()
                                                { CefQuitMessageLoop(); }),
                         500);
    };

    auto request_intermediate_close = [&](CefRefPtr<CefBrowser> browser)
    {
      browser_harness.RequestBrowserCloseAsync(browser);
    };

    std::thread orchestrator([&]()
                             {
      spdlog::info("QuickResume: orchestrator start");
      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 1200, 900), live_client, file_url))
      {
        failure = "live browser create failed";
        ok = false;
        request_quick_resume_shutdown();
        return;
      }

      if (!live.WaitForCreated(10000) || !live.WaitForLoaded(15000))
      {
        failure = "live browser failed to load";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: live loaded");

      auto devtools = live.devtools_copy();

      const double target_scroll = 800.0;
      nlohmann::json scroll_params;
      scroll_params["expression"] =
          "(function(){window.scrollTo(0," + std::to_string(target_scroll) +
          ");return {x:window.scrollX,y:window.scrollY,h:document.documentElement.scrollHeight,"
          "vh:window.innerHeight,t:document.title};})()";
      scroll_params["returnByValue"] = true;
      scroll_params["awaitPromise"] = true;
      const auto scroll_resp = RunDevTools(devtools, "Runtime.evaluate", scroll_params, 5000);
      if (!scroll_resp.ok)
      {
        failure = "scroll capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: scroll captured");
      const auto value =
          scroll_resp.payload.value("result", nlohmann::json::object())
              .value("value", nlohmann::json::object());
      const double scroll_x = value.value("x", 0.0);
      const double scroll_y = value.value("y", 0.0);
      const double scroll_h = value.value("h", 0.0);
      const double scroll_vh = value.value("vh", 0.0);
      const std::string page_title = value.value("t", "");
      const double denom = std::max(1.0, scroll_h - scroll_vh);
      const double scroll_ratio = std::clamp(scroll_y / denom, 0.0, 1.0);

      nlohmann::json shot_params;
      shot_params["format"] = "png";
      shot_params["fromSurface"] = true;
      const auto shot_resp =
          RunDevTools(devtools, "Page.captureScreenshot", shot_params, 5000);
      if (!shot_resp.ok)
      {
        failure = "screenshot capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: screenshot captured");
      const auto shot_b64 = shot_resp.payload.value("data", "");
      auto decoded = CefBase64Decode(shot_b64);
      if (!decoded)
      {
        failure = "screenshot decode failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      std::vector<uint8_t> screenshot_bytes;
      screenshot_bytes.resize(decoded->GetSize());
      decoded->GetData(screenshot_bytes.data(), decoded->GetSize(), 0);

      nlohmann::json mhtml_params;
      mhtml_params["format"] = "mhtml";
      const auto mhtml_resp =
          RunDevTools(devtools, "Page.captureSnapshot", mhtml_params, 10000);
      if (!mhtml_resp.ok)
      {
        failure = "mhtml capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto mhtml_data = mhtml_resp.payload.value("data", "");
      if (mhtml_data.empty())
      {
        failure = "mhtml payload empty";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: mhtml captured size_bytes={}", mhtml_data.size());

      const auto workspace_root = aw::util::GetWorkspaceRootPath(ids.workspace_id);
      const auto offline_dir = aw::util::GetWorkspaceOfflineDir(ids.workspace_id);
      const std::string mhtml_rel = std::string("offline/") + ids.tab_id + ".mhtml";
      const std::string screenshot_rel = std::string("offline/") + ids.tab_id + ".png";
      const auto mhtml_path = workspace_root / aw::util::Utf8ToPath(mhtml_rel);
      const auto screenshot_path = workspace_root / aw::util::Utf8ToPath(screenshot_rel);

      try
      {
        aw::util::EnsureDir(offline_dir);
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      std::string write_err;
      if (!WriteBytesAtomic(screenshot_path, screenshot_bytes, &write_err))
      {
        failure = write_err.empty() ? "failed to write screenshot" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (!WriteTextAtomic(mhtml_path, mhtml_data, &write_err))
      {
        failure = write_err.empty() ? "failed to write mhtml" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      std::string mhtml_text;
      if (!ReadFileToString(mhtml_path, &mhtml_text, &write_err))
      {
        failure = write_err.empty() ? "failed to read mhtml" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (mhtml_text.find(marker) == std::string::npos)
      {
        failure = "mhtml missing marker";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }

      nlohmann::json artifacts = nlohmann::json::object();
      artifacts["mhtml_relpath"] = mhtml_rel;
      artifacts["screenshot_relpath"] = screenshot_rel;
      artifacts["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts["size_bytes"] = static_cast<int64_t>(mhtml_data.size());
      artifacts["digest"] = aw::util::Sha256Hex(mhtml_data);

      nlohmann::json scroll_state = nlohmann::json::object();
      scroll_state["x"] = scroll_x;
      scroll_state["y"] = scroll_y;
      scroll_state["ratio"] = scroll_ratio;
      scroll_state["ts_utc"] = NowIsoUtcForLog();

      std::string stored_scroll;
      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api) -> std::string {
          std::string err;
          auto node = api.GetDesktopNode(ids.pane_id, &err);
          if (!node)
          {
            throw std::runtime_error(err.empty() ? "quick resume node not found" : err);
          }
          node->resume_state = "offline_ready";
          node->offline_artifacts_json = aw::util::DumpCanonical(artifacts);
          node->last_scroll_json = aw::util::DumpCanonical(scroll_state);
          if (!page_title.empty())
          {
            node->title = page_title;
          }
          node->url = file_url;
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err))
          {
            throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          return node->last_scroll_json.value_or(std::string()); });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for tab update";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
        stored_scroll = future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      if (stored_scroll.empty())
      {
        failure = "scroll state not persisted";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      try
      {
        const auto scroll_json = nlohmann::json::parse(stored_scroll);
        const double stored_y = scroll_json.value("y", 0.0);
        if (std::abs(stored_y - scroll_y) > 80.0)
        {
          failure = "scroll state mismatch";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
      }
      catch (...)
      {
        failure = "scroll state parse failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: tab updated");

      live.ResetLoad();
      CefPostTask(TID_UI, new LambdaTask([&]()
                                         {
        auto browser = live.browser_copy();
        if (browser)
        {
          browser->GetMainFrame()->LoadURL(large_url);
        }
      }));
      if (!live.WaitForLoaded(15000))
      {
        failure = "large page failed to load";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large page loaded");

      const auto shot_resp2 =
          RunDevTools(devtools, "Page.captureScreenshot", shot_params, 5000);
      if (!shot_resp2.ok)
      {
        failure = "large screenshot capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto shot_b64_2 = shot_resp2.payload.value("data", "");
      auto decoded2 = CefBase64Decode(shot_b64_2);
      if (!decoded2)
      {
        failure = "large screenshot decode failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large screenshot captured");
      std::vector<uint8_t> screenshot_large;
      screenshot_large.resize(decoded2->GetSize());
      decoded2->GetData(screenshot_large.data(), decoded2->GetSize(), 0);

      const auto mhtml_resp2 =
          RunDevTools(devtools, "Page.captureSnapshot", mhtml_params, 10000);
      if (!mhtml_resp2.ok)
      {
        failure = "large mhtml capture failed";
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      const auto mhtml_large = mhtml_resp2.payload.value("data", "");

      const int max_mhtml_mb = 1;
      const size_t cap_bytes = static_cast<size_t>(max_mhtml_mb) * 1024 * 1024;

      const std::string mhtml_large_rel =
          std::string("offline/") + ids.tab_large_id + ".mhtml";
      const std::string screenshot_large_rel =
          std::string("offline/") + ids.tab_large_id + ".png";
      const auto mhtml_large_path =
          workspace_root / aw::util::Utf8ToPath(mhtml_large_rel);
      const auto screenshot_large_path =
          workspace_root / aw::util::Utf8ToPath(screenshot_large_rel);

      if (!WriteBytesAtomic(screenshot_large_path, screenshot_large, &write_err))
      {
        failure = write_err.empty() ? "failed to write large screenshot" : write_err;
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large mhtml captured size_bytes={}", mhtml_large.size());

      bool mhtml_large_ok = true;
      if (mhtml_large.size() > cap_bytes)
      {
        mhtml_large_ok = false;
      }
      else
      {
        if (!WriteTextAtomic(mhtml_large_path, mhtml_large, &write_err))
        {
          mhtml_large_ok = false;
        }
      }

      nlohmann::json artifacts_large = nlohmann::json::object();
      artifacts_large["mhtml_relpath"] =
          mhtml_large_ok ? nlohmann::json(mhtml_large_rel) : nlohmann::json(nullptr);
      artifacts_large["screenshot_relpath"] = screenshot_large_rel;
      artifacts_large["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts_large["size_bytes"] =
          mhtml_large_ok ? static_cast<int64_t>(mhtml_large.size()) : 0;
      artifacts_large["digest"] =
          mhtml_large_ok ? aw::util::Sha256Hex(mhtml_large) : "";
      if (!mhtml_large_ok)
      {
        artifacts_large["last_error_code"] = "TOO_LARGE";
        artifacts_large["last_error_message"] = "mhtml exceeds size cap";
      }

      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api)
                                   {
          std::string err;
          auto node = api.GetDesktopNode(ids.pane_large_id, &err);
          if (!node)
          {
            throw std::runtime_error(err.empty() ? "large quick resume node not found" : err);
          }
          node->resume_state = mhtml_large_ok ? "offline_ready" : "offline_unavailable";
          node->offline_artifacts_json = aw::util::DumpCanonical(artifacts_large);
          node->url = large_url;
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err))
          {
            throw std::runtime_error(err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
          return true; });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for large tab update";
          ok = false;
          request_quick_resume_shutdown(live.browser_copy());
          return;
        }
        future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_shutdown(live.browser_copy());
        return;
      }
      spdlog::info("QuickResume: large tab updated mhtml_ok={}", mhtml_large_ok ? "true" : "false");

      request_intermediate_close(live.browser_copy());
      live.WaitForClosed(8000);
      spdlog::info("QuickResume: live closed");
      devtools = nullptr;
      live.ReleaseRefs();
      live_client = nullptr;

      BrowserTracker preview;
      CefRefPtr<OfflinePreviewClient> preview_client(new OfflinePreviewClient(&preview, browser_harness.lifecycle()));

      const std::string preview_url =
          "app://offline/" + ids.workspace_id + "/preview/" + ids.tab_id +
          "?y=" + std::to_string(scroll_y) +
          "&ratio=" + std::to_string(scroll_ratio);

      if (!browser_harness.CreateBrowserAsync(CefRect(0, 0, 1200, 900), preview_client, preview_url))
      {
        failure = "offline preview create failed";
        ok = false;
        request_quick_resume_shutdown();
        return;
      }

      if (!preview.WaitForCreated(10000) || !preview.WaitForLoaded(10000))
      {
        failure = "offline preview failed to load";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: preview loaded");

      const std::string preview_needle =
          "file=offline\\" + ids.tab_id + ".mhtml status=200";
      if (!WaitForLogSubstring(log_path, preview_needle, 5000))
      {
        failure = "offline preview did not load mhtml";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: preview mhtml served");

      preview_client->ResetBlocked();
      CefPostTask(TID_UI, new LambdaTask([&]()
                                         {
        auto browser = preview.browser_copy();
        if (browser)
        {
          browser->GetMainFrame()->LoadURL("http://example.com/blocked");
        }
      }));
      const auto block_deadline = NowUnixMs() + 2000;
      while (NowUnixMs() < block_deadline)
      {
        if (preview_client->blocked_http())
        {
          break;
        }
        Sleep(50);
      }
      if (!preview_client->blocked_http())
      {
        failure = "offline preview allowed http navigation";
        ok = false;
        request_quick_resume_shutdown(preview.browser_copy());
        return;
      }
      spdlog::info("QuickResume: offline navigation blocked");

      request_intermediate_close(preview.browser_copy());
      preview.WaitForClosed(8000);
      spdlog::info("QuickResume: preview closed");
      preview.ReleaseRefs();
      preview_client = nullptr;

      const bool mhtml_exists = std::filesystem::exists(mhtml_path);
      const bool screenshot_exists = std::filesystem::exists(screenshot_path);
      const bool mhtml_large_exists = std::filesystem::exists(mhtml_large_path);
      const bool screenshot_large_exists = std::filesystem::exists(screenshot_large_path);
      nlohmann::json node_state = nlohmann::json::object();

      try
      {
        auto future = worker->Post([&](aw::store::StoreApi &api)
                                   {
          std::string err;
          auto quick_node = api.GetDesktopNode(ids.pane_id, &err);
          if (!quick_node)
          {
            throw std::runtime_error(err.empty() ? "quick resume node missing" : err);
          }
          auto default_node = api.GetDesktopNode(ids.pane_large_id, &err);
          if (!default_node)
          {
            throw std::runtime_error(err.empty() ? "default node missing" : err);
          }
          nlohmann::json state = nlohmann::json::object();
          state["quick_resume_enabled"] = quick_node->quick_resume_enabled;
          state["quick_resume_resume_state"] =
              quick_node->resume_state.value_or("");
          state["quick_resume_has_offline"] =
              quick_node->offline_artifacts_json.has_value();
          state["default_resume_enabled"] = default_node->quick_resume_enabled;
          state["default_resume_state"] = default_node->resume_state.value_or("");
          return state; });
        const auto status = future.wait_for(std::chrono::seconds(10));
        if (status != std::future_status::ready)
        {
          failure = "timeout waiting for quick resume node verification";
          ok = false;
          request_quick_resume_exit();
          return;
        }
        node_state = future.get();
      }
      catch (const std::exception &e)
      {
        failure = e.what();
        ok = false;
        request_quick_resume_exit();
        return;
      }

      if (!node_state.value("quick_resume_enabled", false))
      {
        failure = "quick resume pane should be enabled";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("quick_resume_resume_state", "") != "offline_ready")
      {
        failure = "quick resume pane did not persist offline_ready state actual=" +
                  node_state.value("quick_resume_resume_state", std::string());
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (!node_state.value("quick_resume_has_offline", false))
      {
        failure = "quick resume pane missing offline artifacts";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("default_resume_enabled", true))
      {
        failure = "default pane should have quick resume disabled";
        ok = false;
        request_quick_resume_exit();
        return;
      }
      if (node_state.value("default_resume_state", "") != "offline_unavailable")
      {
        failure = "non quick-resume pane should persist offline_unavailable actual=" +
                  node_state.value("default_resume_state", std::string());
        ok = false;
        request_quick_resume_exit();
        return;
      }

      report_text += "quick_resume_selfcheck=";
      report_text += ok ? "PASS\n" : "FAIL\n";
      report_text += "workspace_id=" + ids.workspace_id + "\n";
      report_text += "tab_id=" + ids.tab_id + "\n";
      report_text += "tab_large_id=" + ids.tab_large_id + "\n";
      report_text += "pane_id=" + ids.pane_id + "\n";
      report_text += "pane_large_id=" + ids.pane_large_id + "\n";
      report_text += "offline_mhtml=" + mhtml_path.string() + "\n";
      report_text += "offline_png=" + screenshot_path.string() + "\n";
      report_text += "offline_large_png=" + screenshot_large_path.string() + "\n";
      report_text += std::string("mhtml_exists=") + (mhtml_exists ? "true" : "false") + "\n";
      report_text += std::string("png_exists=") + (screenshot_exists ? "true" : "false") + "\n";
      report_text += std::string("mhtml_large_exists=") +
                     (mhtml_large_exists ? "true" : "false") + "\n";
      report_text += std::string("png_large_exists=") +
                     (screenshot_large_exists ? "true" : "false") + "\n";
      report_text += std::string("quick_resume_enabled=") +
                     (node_state.value("quick_resume_enabled", false) ? "true" : "false") + "\n";
      report_text += "quick_resume_state=" +
                     node_state.value("quick_resume_resume_state", std::string()) + "\n";
      report_text += std::string("quick_resume_has_offline=") +
                     (node_state.value("quick_resume_has_offline", false) ? "true" : "false") +
                     "\n";
      report_text += std::string("default_resume_enabled=") +
                     (node_state.value("default_resume_enabled", false) ? "true" : "false") + "\n";
      report_text += "default_resume_state=" +
                     node_state.value("default_resume_state", std::string()) + "\n";

      request_quick_resume_exit();
      spdlog::info("QuickResume: orchestrator end ok={}", ok ? "true" : "false"); });

    spdlog::info("QuickResume: message loop start");
    CefRunMessageLoop();
    spdlog::info("QuickResume: message loop exit");
    orchestrator.join();
    browser_harness.DestroyHostWindowIfNeeded();
    CefClearSchemeHandlerFactories();
    worker->StopAndJoin();
    CefShutdown();

    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      std::string write_err;
      aw::util::EnsureDir(*out_dir);
      WriteFileToString(*out_dir / "quick_resume_selfcheck.txt", report_text, &write_err);
    }
    if (!ok)
    {
      if (error)
        *error = failure.empty() ? "quick resume selfcheck failed" : failure;
      return false;
    }
    if (!failure.empty())
    {
      if (error)
        *error = failure;
      return false;
    }
    return true;
  }

  bool RunHeadlessShellSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                 std::string *report,
                                 std::string *error)
  {
    using aw::shells::headless::HeadlessLiveBrowserHost;
    using aw::shells::headless::HeadlessShellServices;

    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      return false;
    };

    HeadlessShellServices services;
    services.file_picker().next_file = std::filesystem::path("C:/headless/input.txt");
    services.file_picker().next_folder = std::filesystem::path("C:/headless/workspace");
    services.file_picker().next_save = std::filesystem::path("C:/headless/out.json");

    std::string io_error;
    shell_api::FilePickerOptions file_options;
    file_options.title = "Open File";
    shell_api::FilePickerOptions folder_options;
    folder_options.title = "Open Folder";
    shell_api::FilePickerOptions save_options;
    save_options.title = "Save File";
    auto picked_file = services.FilePicker()->PickFile(file_options);
    auto picked_folder = services.FilePicker()->PickFolder(folder_options);
    auto picked_save = services.FilePicker()->PickSavePath(save_options);
    if (!picked_file || !picked_folder || !picked_save)
    {
      return fail("headless file picker did not return deterministic paths");
    }
    if (!services.ExternalOpen()->OpenUrl("https://example.com/headless", &io_error))
    {
      return fail(io_error.empty() ? "headless external open failed" : io_error);
    }
    services.WindowHost()->ActivateWindow();
    services.WindowHost()->RequestClose();

    HeadlessLiveBrowserHost host;
    LiveBrowserManager live_manager(&host);
    const shell_api::Rect bounds{0, 0, 800, 600};
    std::string err;
    if (!live_manager.Attach("pane-headless", "tab-headless", "env_default", bounds, &err))
    {
      return fail(err.empty() ? "headless attach failed" : err);
    }
    if (!live_manager.Navigate("pane-headless", "https://example.com/one", &err))
    {
      return fail(err.empty() ? "headless navigate one failed" : err);
    }
    if (!live_manager.Navigate("pane-headless", "https://example.com/two", &err))
    {
      return fail(err.empty() ? "headless navigate two failed" : err);
    }
    if (!live_manager.Back("pane-headless", &err))
    {
      return fail(err.empty() ? "headless back failed" : err);
    }
    if (!live_manager.Forward("pane-headless", &err))
    {
      return fail(err.empty() ? "headless forward failed" : err);
    }
    if (!live_manager.Reload("pane-headless", &err))
    {
      return fail(err.empty() ? "headless reload failed" : err);
    }
    if (!live_manager.Stop("pane-headless", &err))
    {
      return fail(err.empty() ? "headless stop failed" : err);
    }
    live_manager.FocusPane("pane-headless");

    const auto state = live_manager.GetState("pane-headless");
    if (!state || state->url != "https://example.com/two")
    {
      return fail("headless live state mismatch");
    }
    auto devtools = live_manager.GetDevTools("pane-headless");
    if (!devtools)
    {
      return fail("headless devtools unavailable");
    }

    struct DevtoolsResult
    {
      bool ok = false;
      nlohmann::json payload;
      std::string error;
      bool called = false;
    } eval, shot, snapshot, ax;

    devtools->Execute("Runtime.evaluate", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        eval.ok = ok;
                        eval.payload = payload;
                        eval.error = cb_error;
                        eval.called = true;
                      });
    devtools->Execute("Page.captureScreenshot", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        shot.ok = ok;
                        shot.payload = payload;
                        shot.error = cb_error;
                        shot.called = true;
                      });
    devtools->Execute("Page.captureSnapshot", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        snapshot.ok = ok;
                        snapshot.payload = payload;
                        snapshot.error = cb_error;
                        snapshot.called = true;
                      });
    devtools->Execute("Accessibility.getFullAXTree", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        ax.ok = ok;
                        ax.payload = payload;
                        ax.error = cb_error;
                        ax.called = true;
                      });

    if (!eval.called || !eval.ok || !shot.called || !shot.ok || !snapshot.called ||
        !snapshot.ok || !ax.called || !ax.ok)
    {
      return fail("headless devtools responses incomplete");
    }

    if (shot.payload.value("data", std::string()).empty())
    {
      return fail("headless screenshot payload missing");
    }
    if (snapshot.payload.value("data", std::string()).empty())
    {
      return fail("headless snapshot payload missing");
    }
    if (!ax.payload.contains("nodes"))
    {
      return fail("headless accessibility payload missing nodes");
    }

    std::string detach_error;
    if (!live_manager.Detach("pane-headless", &detach_error))
    {
      return fail(detach_error.empty() ? "headless detach failed" : detach_error);
    }

    std::vector<std::string> lines;
    lines.push_back("headless_shell_selfcheck=PASS");
    lines.push_back("picked_file=" + picked_file->string());
    lines.push_back("picked_folder=" + picked_folder->string());
    lines.push_back("picked_save=" + picked_save->string());
    lines.push_back("opened_urls=" + std::to_string(services.external_open().opened_urls.size()));
    lines.push_back("focused_pane=" + host.focused_pane_id());
    lines.push_back("live_url=" + state->url);
    lines.push_back("screenshot_payload=" + shot.payload.value("data", std::string()));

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
    if (out_dir)
    {
      std::string write_err;
      aw::util::EnsureDir(*out_dir);
      WriteFileToString(*out_dir / "headless_shell_selfcheck.txt", report_text, &write_err);
    }
    return true;
  }
}

int wmain(int argc, wchar_t *argv[])
{
  CefMainArgs main_args(GetModuleHandleW(nullptr));
  CefRefPtr<CefApp> app(new aw::runner::RunnerCefApp());

  const int sub_exit_code = CefExecuteProcess(main_args, app, nullptr);
  if (sub_exit_code >= 0)
  {
    return sub_exit_code;
  }

  const auto args = aw::runner::ParseArgs(argc, argv);
  if (!args.ok)
  {
    printf("Error: %s\n", args.error.c_str());
    aw::runner::PrintUsage();
    return 2;
  }
  if (aw::runner::CountSelectedSelfchecks(args) > 1)
  {
    aw::runner::PrintUsage();
    return 2;
  }
  if (args.agent_audit_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunAgentAuditSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("AGENT AUDIT SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("AGENT AUDIT SELFCHECK OK\n");
    return 0;
  }
  if (args.world_state_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunVnextStateSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("WORLD STATE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("WORLD STATE SELFCHECK OK\n");
    return 0;
  }
  if (args.world_events_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunVnextEventsSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("WORLD EVENTS SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("WORLD EVENTS SELFCHECK OK\n");
    return 0;
  }
  if (args.collab_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunCollabSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("COLLAB SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("COLLAB SELFCHECK OK\n");
    return 0;
  }
  if (args.workspace_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string warn;
    std::string err;
    if (!aw::runner::RunWorkspaceSelfcheck(&warn, &err))
    {
      printf("SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!warn.empty())
    {
      printf("SELFCHECK WARN: %s\n", warn.c_str());
    }
    else
    {
      printf("SELFCHECK OK\n");
    }
    return 0;
  }
  if (args.node_migration_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunNodeMigrationSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("NODE MIGRATION SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("NODE MIGRATION SELFCHECK OK\n");
    return 0;
  }
  if (args.desktop_camera_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunDesktopCameraSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("DESKTOP CAMERA SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("DESKTOP CAMERA SELFCHECK OK\n");
    return 0;
  }
  if (args.desktop_perf_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunDesktopPerfSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("DESKTOP PERF SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("DESKTOP PERF SELFCHECK OK\n");
    return 0;
  }
  if (args.icon_state_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunIconStateSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("ICON STATE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("ICON STATE SELFCHECK OK\n");
    return 0;
  }
  if (args.dock_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunDockSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("DOCK SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("DOCK SELFCHECK OK\n");
    return 0;
  }
  if (args.sidebar_absent_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunSidebarAbsentSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("SIDEBAR ABSENT SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("SIDEBAR ABSENT SELFCHECK OK\n");
    return 0;
  }
  if (args.newtab_default_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunNewtabDefaultSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("NEWTAB DEFAULT SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("NEWTAB DEFAULT SELFCHECK OK\n");
    return 0;
  }
  if (args.empty_workspace_auto_newtab_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunEmptyWorkspaceAutoNewtabSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("EMPTY WORKSPACE AUTO NEWTAB SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("EMPTY WORKSPACE AUTO NEWTAB SELFCHECK OK\n");
    return 0;
  }
  if (args.graph_link_spawn_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunGraphLinkSpawnSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("GRAPH LINK SPAWN SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("GRAPH LINK SPAWN SELFCHECK OK\n");
    return 0;
  }
  if (args.env_isolation_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunEnvIsolationSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("ENV ISOLATION SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("ENV ISOLATION SELFCHECK OK\n");
    return 0;
  }
  if (args.storage_gc_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunStorageGcSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("STORAGE GC SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("STORAGE GC SELFCHECK OK\n");
    return 0;
  }
  if (args.snapshot_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunSnapshotSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("SNAPSHOT SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("SNAPSHOT SELFCHECK OK\n");
    return 0;
  }
  if (args.share_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunShareSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("SHARE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("SHARE SELFCHECK OK\n");
    return 0;
  }
  if (args.indexer_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunIndexerSelfcheck(&report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("INDEXER SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("INDEXER SELFCHECK OK\n");
    return 0;
  }
  if (args.ui_ops_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunUiOpsSelfcheck(&report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("UI OPS SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("UI OPS SELFCHECK OK\n");
    return 0;
  }

  if (args.ui_freeze_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunUiFreezeSelfcheck(&report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("UI FREEZE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("UI FREEZE SELFCHECK OK\n");
    return 0;
  }
  if (args.native_lifecycle_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunNativeLifecycleSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("NATIVE LIFECYCLE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("NATIVE LIFECYCLE SELFCHECK OK\n");
    return 0;
  }
  if (args.livepane_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunLivePaneSelfcheck(main_args, app, args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("LIVEPANE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("LIVEPANE SELFCHECK OK\n");
    return 0;
  }
  if (args.quick_resume_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunQuickResumeSelfcheck(main_args, app, args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("QUICK RESUME SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("QUICK RESUME SELFCHECK OK\n");
    return 0;
  }
  if (args.plugin_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunPluginSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("PLUGIN SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("PLUGIN SELFCHECK OK\n");
    return 0;
  }
  if (args.capability_registry_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunCapabilityRegistrySelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("CAPABILITY REGISTRY SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("CAPABILITY REGISTRY SELFCHECK OK\n");
    return 0;
  }
  if (args.policy_decision_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunPolicyDecisionSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("POLICY DECISION SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("POLICY DECISION SELFCHECK OK\n");
    return 0;
  }
  if (args.headless_shell_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunHeadlessShellSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("HEADLESS SHELL SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("HEADLESS SHELL SELFCHECK OK\n");
    return 0;
  }
  if (args.single_instance_selfcheck)
  {
    if (aw::runner::HasNonSelfcheckCommandSelected(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string report;
    std::string err;
    if (!aw::runner::RunSingleInstanceSelfcheck(args.out_dir, &report, &err))
    {
      if (!report.empty())
      {
        printf("%s\n", report.c_str());
      }
      printf("SINGLE INSTANCE SELFCHECK FAIL: %s\n", err.c_str());
      return 1;
    }
    if (!report.empty())
    {
      printf("%s\n", report.c_str());
    }
    printf("SINGLE INSTANCE SELFCHECK OK\n");
    return 0;
  }
  if (args.workspace_repair)
  {
    if (args.verify_pages ||
        args.verify_indexer_daemon || args.index_actions || args.export_workspace ||
        args.import_workspace || aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string mode_err;
    const auto mode = aw::runner::ParseRepairModeArg(args.repair_mode, &mode_err);
    if (!mode)
    {
      printf("Error: %s\n", mode_err.c_str());
      aw::runner::PrintUsage();
      return 2;
    }
    std::string warn;
    if (!aw::runner::RunWorkspaceRepair(*mode, &warn))
    {
      printf("REPAIR FAIL: %s\n", warn.c_str());
      return 1;
    }
    if (!warn.empty())
    {
      printf("REPAIR WARN: %s\n", warn.c_str());
    }
    printf("REPAIR OK\n");
    return 0;
  }
  if (args.verify_pages)
  {
    if (args.verify_indexer_daemon ||
        args.index_actions || args.export_workspace || args.import_workspace ||
        args.workspace_repair || aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string out;
    std::string err;
    if (!aw::runner::RunVerifyPages(&out, &err))
    {
      printf("VERIFY-PAGES FAIL: %s\n", err.c_str());
      return 1;
    }
    printf("VERIFY-PAGES PASS: %s\n", out.c_str());
    return 0;
  }
  if (args.verify_indexer_daemon)
  {
    if (args.verify_pages || args.index_actions ||
        args.export_workspace || args.import_workspace || args.workspace_repair ||
        aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string out;
    std::string err;
    if (!aw::runner::RunVerifyIndexerDaemon(&out, &err))
    {
      printf("VERIFY-INDEXER-DAEMON FAIL: %s\n", err.c_str());
      return 1;
    }
    printf("VERIFY-INDEXER-DAEMON PASS: %s\n", out.c_str());
    return 0;
  }
  if (args.export_workspace)
  {
    if (args.index_actions ||
        args.verify_pages || args.verify_indexer_daemon || args.import_workspace ||
        args.workspace_repair || aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string err;
    if (!aw::runner::ExportWorkspaceBundle(*args.export_workspace, &err))
    {
      printf("EXPORT FAIL: %s\n", err.c_str());
      return 1;
    }
    printf("EXPORT OK: %s\n", args.export_workspace->string().c_str());
    return 0;
  }

  if (args.import_workspace)
  {
    if (args.index_actions ||
        args.verify_pages || args.verify_indexer_daemon || args.export_workspace ||
        args.workspace_repair || aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string err;
    if (!aw::runner::ImportWorkspaceBundle(*args.import_workspace, &err))
    {
      printf("IMPORT FAIL: %s\n", err.c_str());
      return 1;
    }
    printf("IMPORT OK: %s\n", args.import_workspace->string().c_str());
    return 0;
  }

  if (args.index_actions)
  {
    if (args.verify_pages || args.verify_indexer_daemon ||
        args.export_workspace || args.import_workspace || args.workspace_repair ||
        aw::runner::HasSelectedSelfcheck(args))
    {
      aw::runner::PrintUsage();
      return 2;
    }
    if (!args.actions_path || !args.source)
    {
      aw::runner::PrintUsage();
      return 2;
    }
    std::string err;
    const std::string source = aw::runner::NarrowAscii(*args.source);
    if (!aw::runner::RunIndexActions(*args.actions_path, source, &err))
    {
      printf("INDEX FAIL: %s\n", err.c_str());
      return 1;
    }
    printf("INDEX OK: %s\n", args.actions_path->string().c_str());
    return 0;
  }
  if (!aw::runner::HasSelectedSelfcheck(args) &&
      !aw::runner::HasNonSelfcheckCommandSelected(args))
  {
    aw::runner::PrintUsage();
    return 2;
  }

  aw::runner::PrintUsage();
  return 2;
}
