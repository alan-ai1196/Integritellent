#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <chrono>
#include <condition_variable>
#include <mutex>

#include "../../shells/headless-shell/headless_live_browser_host.h"
#include "../../shells/headless-shell/headless_shell_services.h"
#include "app/live_browser_manager.h"
#include "runner-common/world_state_selfcheck.h"
#include "runner-common/world_events_selfcheck.h"
#include "runner-common/share_selfcheck.h"
#include "runner-common/snapshot_selfcheck.h"
#include "contracts/capability_descriptor.h"
#include "contracts/discovery_report.h"
#include "integrations/plugin_runtime.h"
#include "integrations/storage_governance.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "policy/policy_decision.h"
#include "policy/policy_subject_descriptor.h"
#include "runtime/capability_registry.h"
#include "util/fs.h"
#include "util/app_paths.h"

namespace aw::runner::core
{
  struct Args
  {
    bool headless_shell_selfcheck = false;
    bool plugin_selfcheck = false;
    bool capability_registry_selfcheck = false;
    bool policy_decision_selfcheck = false;
    bool storage_gc_selfcheck = false;
    bool env_isolation_selfcheck = false;
    bool world_state_selfcheck = false;
    bool world_events_selfcheck = false;
    bool share_selfcheck = false;
    bool snapshot_selfcheck = false;
    bool contract_semantics_selfcheck = false;
    std::optional<std::filesystem::path> out_dir;
    bool ok = true;
    std::string error;
  };

  std::string NarrowAscii(std::string_view value)
  {
    return std::string(value);
  }

  Args ParseArgs(int argc, char *argv[])
  {
    Args out;
    for (int index = 1; index < argc; ++index)
    {
      std::string_view arg(argv[index]);
      if (arg == "--headless-shell-selfcheck")
      {
        out.headless_shell_selfcheck = true;
      }
      else if (arg == "--plugin-selfcheck")
      {
        out.plugin_selfcheck = true;
      }
      else if (arg == "--capability-registry-selfcheck")
      {
        out.capability_registry_selfcheck = true;
      }
      else if (arg == "--policy-decision-selfcheck")
      {
        out.policy_decision_selfcheck = true;
      }
      else if (arg == "--storage-gc-selfcheck")
      {
        out.storage_gc_selfcheck = true;
      }
      else if (arg == "--env-isolation-selfcheck")
      {
        out.env_isolation_selfcheck = true;
      }
      else if (arg == "--world-state-selfcheck")
      {
        out.world_state_selfcheck = true;
      }
      else if (arg == "--world-events-selfcheck")
      {
        out.world_events_selfcheck = true;
      }
      else if (arg == "--share-selfcheck")
      {
        out.share_selfcheck = true;
      }
      else if (arg == "--snapshot-selfcheck")
      {
        out.snapshot_selfcheck = true;
      }
      else if (arg == "--contract-semantics-selfcheck")
      {
        out.contract_semantics_selfcheck = true;
      }
      else if (arg.rfind("--out-dir=", 0) == 0)
      {
        out.out_dir = std::filesystem::path(std::string(arg.substr(10)));
      }
      else
      {
        out.ok = false;
        out.error = "unknown argument: " + NarrowAscii(arg);
        return out;
      }
    }

    const int selected = static_cast<int>(out.headless_shell_selfcheck) +
                         static_cast<int>(out.plugin_selfcheck) +
                         static_cast<int>(out.capability_registry_selfcheck) +
                         static_cast<int>(out.policy_decision_selfcheck) +
                         static_cast<int>(out.storage_gc_selfcheck) +
                         static_cast<int>(out.env_isolation_selfcheck) +
                         static_cast<int>(out.world_state_selfcheck) +
                         static_cast<int>(out.world_events_selfcheck) +
                         static_cast<int>(out.share_selfcheck) +
                         static_cast<int>(out.snapshot_selfcheck) +
                         static_cast<int>(out.contract_semantics_selfcheck);
    if (selected != 1)
    {
      out.ok = false;
      out.error = "select exactly one selfcheck";
    }
    return out;
  }

  void PrintUsage()
  {
    printf("Usage: IntegritellentRunner [--headless-shell-selfcheck | --plugin-selfcheck | --capability-registry-selfcheck | --policy-decision-selfcheck | --storage-gc-selfcheck | --env-isolation-selfcheck | --world-state-selfcheck | --world-events-selfcheck | --share-selfcheck | --snapshot-selfcheck | --contract-semantics-selfcheck] [--out-dir=PATH]\n");
  }

  void WriteReport(const std::optional<std::filesystem::path> &out_dir,
                   const std::string &name,
                   const std::string &report)
  {
    if (!out_dir)
    {
      return;
    }
    util::EnsureDir(*out_dir);
    std::ofstream out(*out_dir / name, std::ios::binary | std::ios::trunc);
    out << report;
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

    std::string io_error;
    if (!services.ExternalOpen()->OpenUrl("https://example.com/headless", &io_error))
    {
      return fail(io_error.empty() ? "headless external open failed" : io_error);
    }
    std::mutex task_mu;
    std::condition_variable task_cv;
    bool immediate_ran = false;
    bool delayed_ran = false;
    services.TaskRunner()->Post([&]()
                                {
                                  std::lock_guard<std::mutex> lock(task_mu);
                                  immediate_ran = true;
                                  task_cv.notify_all();
                                });
    services.TaskRunner()->PostDelayed(std::chrono::milliseconds(10), [&]()
                                       {
                                         std::lock_guard<std::mutex> lock(task_mu);
                                         delayed_ran = true;
                                         task_cv.notify_all();
                                       });
    {
      std::unique_lock<std::mutex> lock(task_mu);
      if (!task_cv.wait_for(lock, std::chrono::seconds(2), [&]()
                            { return immediate_ran && delayed_ran; }))
      {
        return fail("headless task runner did not execute queued work");
      }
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
    if (!live_manager.Back("pane-headless", &err) ||
        !live_manager.Forward("pane-headless", &err) ||
        !live_manager.Reload("pane-headless", &err) ||
        !live_manager.Stop("pane-headless", &err))
    {
      return fail(err.empty() ? "headless browser action failed" : err);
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

    struct Result
    {
      bool ok = false;
      nlohmann::json payload;
      std::string err;
      bool called = false;
    };

    Result eval, shot, snapshot, ax;
    devtools->Execute("Runtime.evaluate", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        eval.ok = ok;
                        eval.payload = payload;
                        eval.err = cb_error;
                        eval.called = true;
                      });
    devtools->Execute("Page.captureScreenshot", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        shot.ok = ok;
                        shot.payload = payload;
                        shot.err = cb_error;
                        shot.called = true;
                      });
    devtools->Execute("Page.captureSnapshot", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        snapshot.ok = ok;
                        snapshot.payload = payload;
                        snapshot.err = cb_error;
                        snapshot.called = true;
                      });
    devtools->Execute("Accessibility.getFullAXTree", nlohmann::json::object(),
                      [&](bool ok, const nlohmann::json &payload, const std::string &cb_error)
                      {
                        ax.ok = ok;
                        ax.payload = payload;
                        ax.err = cb_error;
                        ax.called = true;
                      });

    if (!eval.called || !eval.ok || !shot.called || !shot.ok || !snapshot.called ||
        !snapshot.ok || !ax.called || !ax.ok)
    {
      return fail("headless devtools responses incomplete");
    }

    std::string detach_error;
    if (!live_manager.Detach("pane-headless", &detach_error))
    {
      return fail(detach_error.empty() ? "headless detach failed" : detach_error);
    }

    std::string report_text;
    report_text += "headless_shell_selfcheck=PASS\n";
    report_text += "picked_file=" + picked_file->string() + "\n";
    report_text += "picked_folder=" + picked_folder->string() + "\n";
    report_text += "picked_save=" + picked_save->string() + "\n";
    report_text += "opened_urls=" + std::to_string(services.external_open().opened_urls.size()) + "\n";
    report_text += "task_runner_immediate=true\n";
    report_text += "task_runner_delayed=true\n";
    report_text += "live_url=" + state->url + "\n";
    report_text += "screenshot_payload=" + shot.payload.value("data", std::string()) + "\n";
    if (report)
    {
      *report = report_text;
    }
    WriteReport(out_dir, "headless_shell_selfcheck.txt", report_text);
    return true;
  }

  bool RunPluginSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                          std::string *report,
                          std::string *error)
  {
    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      return false;
    };

    try
    {
      std::vector<aw::integrations::PluginManifest> manifests;
      std::string err;
      if (!aw::integrations::LoadPluginManifests(&manifests, &err))
      {
        return fail(err.empty() ? "LoadPluginManifests failed" : err);
      }
      if (manifests.empty())
      {
        return fail("no plugin manifests loaded");
      }

      aw::engine::runtime::CommandRegistry command_registry;
      aw::engine::runtime::ContextActionRegistry context_registry;
      aw::engine::runtime::SettingsRegistry settings_registry;
      if (!aw::integrations::LoadCommandRegistry(&command_registry, &err) ||
          !aw::integrations::LoadContextActionRegistry(&context_registry, &err) ||
          !aw::integrations::LoadSettingsRegistry(&settings_registry, &err))
      {
        return fail(err.empty() ? "plugin registry build failed" : err);
      }

      const auto sample_it = std::find_if(
          manifests.begin(),
          manifests.end(),
          [](const aw::integrations::PluginManifest &manifest)
          { return manifest.plugin_id == "com.integritellent.sample"; });
      if (sample_it == manifests.end())
      {
        return fail("sample plugin manifest missing");
      }
      if (sample_it->capabilities.empty() ||
          !sample_it->capabilities.front().source_manifest_ref ||
          sample_it->capabilities.front().source_manifest_ref->empty())
      {
        return fail("sample plugin capability source_manifest_ref missing");
      }

      std::string report_text;
      report_text += "plugin_selfcheck=PASS\n";
      report_text += "plugin_count=" + std::to_string(manifests.size()) + "\n";
      report_text += "sample_manifest_path=" + sample_it->manifest_path.string() + "\n";
      report_text += "sample_capability_count=" + std::to_string(sample_it->capabilities.size()) + "\n";
      report_text += "command_registry_size=" + std::to_string(command_registry.List().size()) + "\n";
      report_text += "context_action_registry_size=" + std::to_string(context_registry.List().size()) + "\n";
      report_text += "settings_registry_size=" + std::to_string(settings_registry.Find(sample_it->plugin_id).has_value() ? 1 : 0) + "\n";
      if (report)
      {
        *report = report_text;
      }
      WriteReport(out_dir, "plugin_selfcheck.txt", report_text);
      return true;
    }
    catch (const std::exception &e)
    {
      return fail(std::string("plugin selfcheck exception: ") + e.what());
    }
    catch (...)
    {
      return fail("plugin selfcheck unknown exception");
    }
  }

  bool RunCapabilityRegistrySelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                      std::string *report,
                                      std::string *error)
  {
    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      return false;
    };

    aw::engine::runtime::CapabilityRegistry registry;
    std::string err;
    if (!aw::integrations::LoadCapabilityRegistry(&registry, &err))
    {
      return fail(err.empty() ? "LoadCapabilityRegistry failed" : err);
    }
    const auto builtin = aw::engine::runtime::BuiltinCapabilityDescriptors();
    if (registry.size() < builtin.size())
    {
      return fail("capability registry smaller than builtin descriptor set");
    }
    if (!registry.Find("builtin.event.stream.query") ||
        !registry.Find("builtin.plugin.registry.query") ||
        !registry.Find("builtin.ui.settings.query"))
    {
      return fail("missing builtin capabilities");
    }

    std::string report_text;
    report_text += "capability_registry_selfcheck=PASS\n";
    report_text += "builtin_capability_count=" + std::to_string(builtin.size()) + "\n";
    report_text += "registry_size=" + std::to_string(registry.size()) + "\n";
    if (report)
    {
      *report = report_text;
    }
    WriteReport(out_dir, "capability_registry_selfcheck.txt", report_text);
    return true;
  }

  bool RunPolicyDecisionSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      return false;
    };

    auto make_descriptor = [](const std::string &capability_id,
                              const std::vector<std::string> &required_permissions,
                              aw::engine::contracts::AuditLevel audit_level,
                              const aw::engine::contracts::CapabilityStorageProfile &storage_profile,
                              const std::vector<std::string> &side_effects,
                              const std::vector<std::string> &capability_refs = std::vector<std::string>{})
    {
      aw::engine::contracts::CapabilityDescriptor descriptor;
      descriptor.capability_id = capability_id;
      descriptor.provider_kind = aw::engine::contracts::ProviderKind::kPlugin;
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
    auto missing_permission = aw::engine::policy::EvaluatePolicyDecision(
        make_descriptor("selfcheck.missing_permission",
                        {"modify_workspace"},
              aw::engine::contracts::AuditLevel::kBasic,
                        no_storage,
                        {"workspace_write"}),
        aw::engine::policy::PolicyRuntimeContext{
            .actor = "local_agent",
            .actor_grants = std::vector<std::string>{},
        });
    if (missing_permission.allow || missing_permission.denial_reasons.empty())
    {
      return fail("missing required_permissions should deny");
    }

    auto audit_required = aw::engine::policy::EvaluatePolicyDecision(
        make_descriptor("selfcheck.audit_required",
                        {"modify_workspace"},
              aw::engine::contracts::AuditLevel::kRequired,
                        no_storage,
                        {"workspace_write"}),
        aw::engine::policy::PolicyRuntimeContext{
            .actor = "local_user",
            .audit_sink_available = false,
        });
    if (audit_required.allow)
    {
      return fail("audit_level=required without sink should deny");
    }

    auto storage_missing = aw::engine::policy::EvaluatePolicyDecision(
        make_descriptor("selfcheck.storage_missing",
                        {"write_artifacts"},
              aw::engine::contracts::AuditLevel::kBasic,
                        no_storage,
                        {"artifact_generation"}),
        aw::engine::policy::PolicyRuntimeContext{
            .actor = "local_user",
            .persistent_write_requested = true,
            .requested_storage_classes = {"offline_assets"},
        });
    if (storage_missing.allow)
    {
      return fail("missing storage profile should deny persistent write");
    }

    std::string report_text;
    report_text += "policy_decision_selfcheck=PASS\n";
    report_text += "missing_required_permissions=deny\n";
    report_text += "audit_required_without_sink=deny\n";
    report_text += "missing_storage_profile_persistent_write=deny\n";
    if (report)
    {
      *report = report_text;
    }
    WriteReport(out_dir, "policy_decision_selfcheck.txt", report_text);
    return true;
  }

  bool RunStorageGcSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                             std::string *report,
                             std::string *error)
  {
    const auto base = std::filesystem::temp_directory_path() / "core_storage_gc_selfcheck";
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

    auto make_blob = [](const std::filesystem::path &path, size_t size_bytes, std::string *err) -> bool
    {
      aw::util::EnsureDir(path.parent_path());
      std::ofstream out(path, std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (err)
        {
          *err = "failed to open blob path: " + path.string();
        }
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
          {
            *err = "failed to write blob: " + path.string();
          }
          return false;
        }
        written += n;
      }
      return true;
    };

    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      return false;
    };

    try
    {
      const auto appdata_dir = base / "Integritellent";
      aw::util::EnsureDir(appdata_dir);
      std::string io_err;
      if (!make_blob(appdata_dir / "temp_cache" / "temp.bin", 700 * 1024, &io_err) ||
          !make_blob(appdata_dir / "collab_cache" / "collab.bin", 500 * 1024, &io_err) ||
          !make_blob(appdata_dir / "workspaces" / "ws_1" / "offline" / "offline.mhtml",
                     400 * 1024, &io_err) ||
          !make_blob(appdata_dir / "workspace" / "snapshots" / "snap.json", 300 * 1024, &io_err))
      {
        return fail(io_err);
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
      auto plan = integrations::BuildStorageGcPlan(appdata_dir, parsed_cfg);
      if (!plan.over_quota || plan.candidates.empty())
      {
        return fail("expected over-quota storage GC plan with candidates");
      }

      size_t deleted_entries = 0;
      uint64_t freed_bytes = 0;
      std::string gc_err;
      if (!integrations::ApplyStorageGcPlan(plan, &deleted_entries, &freed_bytes, &gc_err))
      {
        return fail(gc_err.empty() ? "ApplyStorageGcPlan failed" : gc_err);
      }
      auto after = integrations::ComputeStorageUsage(appdata_dir);
      if (after.total_bytes >= before.total_bytes)
      {
        return fail("gc did not reduce usage");
      }

      parsed_cfg.degraded_mode = true;
      if (!integrations::ShouldBlockNewPersistentAssets(parsed_cfg))
      {
        return fail("degraded mode did not block persistent assets");
      }

      std::string report_text;
      report_text += "storage_gc_selfcheck=PASS\n";
      report_text += "before_total_bytes=" + std::to_string(before.total_bytes) + "\n";
      report_text += "after_total_bytes=" + std::to_string(after.total_bytes) + "\n";
      report_text += "gc_candidates=" + std::to_string(plan.candidates.size()) + "\n";
      report_text += "deleted_entries=" + std::to_string(deleted_entries) + "\n";
      report_text += "freed_bytes=" + std::to_string(freed_bytes) + "\n";
      report_text += "delete_mode=permanent\n";
      report_text += "persistent_assets_blocked=true\n";
      if (report)
      {
        *report = report_text;
      }
      WriteReport(out_dir, "storage_gc_selfcheck.txt", report_text);
      return true;
    }
    catch (const std::exception &e)
    {
      return fail(e.what());
    }
  }

  bool RunEnvIsolationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error)
  {
    struct ScopedEnvVar
    {
      ScopedEnvVar(const char *name, const std::string &value) : name_(name)
      {
      #if defined(_WIN32)
        char *current = nullptr;
        size_t current_len = 0;
        if (_dupenv_s(&current, &current_len, name) == 0 && current)
        {
          had_old_ = true;
          old_value_ = current;
          free(current);
        }
        _putenv_s(name, value.c_str());
      #else
        const char *current = std::getenv(name);
        if (current)
        {
          had_old_ = true;
          old_value_ = current;
        }
        setenv(name, value.c_str(), 1);
      #endif
      }
      ~ScopedEnvVar()
      {
      #if defined(_WIN32)
        _putenv_s(name_, had_old_ ? old_value_.c_str() : "");
      #else
        if (had_old_)
        {
          setenv(name_, old_value_.c_str(), 1);
        }
        else
        {
          unsetenv(name_);
        }
      #endif
      }

      const char *name_;
      bool had_old_ = false;
      std::string old_value_;
    };

    const auto base = std::filesystem::temp_directory_path() / "core_env_isolation_selfcheck";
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

    ScopedEnvVar scoped_appdata("APPDATA", base.string());
    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([](aw::store::StoreApi &api)
                              {
      struct Output
      {
        bool ok = false;
        std::string report;
        std::string error;
      } out;

      std::vector<std::string> lines;
      auto fail = [&](const std::string &message)
      {
        throw std::runtime_error(message);
      };
      auto sanitize_env_id_for_path = [](const std::string &env_id)
      {
        std::string out;
        out.reserve(env_id.size());
        for (char ch : env_id)
        {
          const bool ok =
              (ch >= 'a' && ch <= 'z') ||
              (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') ||
              ch == '-' || ch == '_';
          out.push_back(ok ? ch : '_');
        }
        return out.empty() ? std::string("env_default") : out;
      };

      try
      {
        std::string err;
        if (!aw::store::SeedWorkspace(api, &err))
        {
          fail(err.empty() ? "SeedWorkspace failed" : err);
        }

        std::vector<aw::store::EnvironmentRow> environments;
        if (!api.ListEnvironments(&environments, &err) || environments.empty())
        {
          fail(err.empty() ? "ListEnvironments failed" : err);
        }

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
        if (!api.SetDefaultEnvironment(env_a.env_id, &err))
        {
          fail(err.empty() ? "SetDefaultEnvironment failed" : err);
        }

        aw::store::WorkspaceRow ws;
        if (!api.CreateWorkspace("Env Isolation Selfcheck", std::nullopt, std::nullopt, false, &ws, &err))
        {
          fail(err.empty() ? "CreateWorkspace failed" : err);
        }

        aw::store::DesktopNodeRow pane_a;
        if (!api.CreateDesktopNode(ws.workspace_id,
                                   "pane",
                                   "open",
                                   std::optional<std::string>("Env A Pane"),
                                   std::optional<std::string>("https://example.com/a"),
                                   std::nullopt,
                                   std::optional<std::string>("#16a34a"),
                                   false,
                                   std::optional<std::string>("live_loading"),
                                   std::nullopt,
                                   std::nullopt,
                                   std::nullopt,
                                   20.0,
                                   20.0,
                                   420.0,
                                   280.0,
                                   std::nullopt,
                                   true,
                                   std::optional<std::string>("tab_env_a"),
                                   &pane_a,
                                   &err))
        {
          fail(err.empty() ? "CreateDesktopNode A failed" : err);
        }

        aw::store::DesktopNodeRow pane_b;
        if (!api.CreateDesktopNode(ws.workspace_id,
                                   "pane",
                                   "open",
                                   std::optional<std::string>("Env B Pane"),
                                   std::optional<std::string>("https://example.com/b"),
                                   std::nullopt,
                                   std::optional<std::string>("#2563eb"),
                                   false,
                                   std::optional<std::string>("live_loading"),
                                   std::nullopt,
                                   std::nullopt,
                                   std::nullopt,
                                   80.0,
                                   80.0,
                                   420.0,
                                   280.0,
                                   std::nullopt,
                                   false,
                                   std::optional<std::string>("tab_env_b"),
                                   &pane_b,
                                   &err))
        {
          fail(err.empty() ? "CreateDesktopNode B failed" : err);
        }

        aw::store::PaneEnvBindingRow binding_a;
        if (!api.BindPaneToEnvironment(pane_a.node_id, env_a.env_id, &binding_a, &err))
        {
          fail(err.empty() ? "BindPaneToEnvironment A failed" : err);
        }
        aw::store::PaneEnvBindingRow binding_b;
        if (!api.BindPaneToEnvironment(pane_b.node_id, env_b.env_id, &binding_b, &err))
        {
          fail(err.empty() ? "BindPaneToEnvironment B failed" : err);
        }

        auto check_a = api.GetPaneEnvironmentBinding(pane_a.node_id, &err);
        auto check_b = api.GetPaneEnvironmentBinding(pane_b.node_id, &err);
        if (!check_a || check_a->env_id != env_a.env_id || !check_b || check_b->env_id != env_b.env_id)
        {
          fail(err.empty() ? "pane environment binding not persisted" : err);
        }

        const auto appdata_dir = aw::util::GetAppDataDir();
        const auto cache_a = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_a.env_id);
        const auto cache_b = appdata_dir / "env_cache" / sanitize_env_id_for_path(env_b.env_id);
        if (cache_a == cache_b)
        {
          fail("env cache path collision detected");
        }

        aw::util::EnsureDir(cache_a);
        aw::util::EnsureDir(cache_b);
        std::ofstream(cache_a / "probe.txt", std::ios::binary | std::ios::trunc) << "env=" << env_a.env_id;
        std::ofstream(cache_b / "probe.txt", std::ios::binary | std::ios::trunc) << "env=" << env_b.env_id;

        std::vector<aw::store::PaneEnvBindingRow> all_bindings;
        if (!api.ListPaneEnvironmentBindings(&all_bindings, &err))
        {
          fail(err.empty() ? "ListPaneEnvironmentBindings failed" : err);
        }

        out.ok = true;
        out.report = "env_isolation_selfcheck=PASS\n";
        out.report += "cache_a=" + cache_a.string() + "\n";
        out.report += "cache_b=" + cache_b.string() + "\n";
        out.report += "pane_env_bindings=" + std::to_string(all_bindings.size()) + "\n";
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error = e.what();
        out.report = "env_isolation_selfcheck=FAIL\nerror=" + out.error + "\n";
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
    WriteReport(out_dir, "env_isolation_selfcheck.txt", result.report);
    return result.ok;
  }

  bool RunContractSemanticsSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                     std::string *report,
                                     std::string *error)
  {
    auto fail = [&](const std::string &message)
    {
      if (error)
      {
        *error = message;
      }
      std::string fail_report = "contract_semantics_selfcheck=FAIL\n";
      fail_report += "error=" + message + "\n";
      if (report)
      {
        *report = fail_report;
      }
      WriteReport(out_dir, "contract_semantics_selfcheck.txt", fail_report);
      return false;
    };

    aw::engine::contracts::CapabilityDescriptor descriptor;
    nlohmann::json descriptor_base = {
        {"capability_id", "selfcheck.contract.parse"},
        {"provider_kind", "plugin"},
        {"provider_id", "selfcheck.plugin"},
        {"display_name", "Contract Parse Selfcheck"},
        {"description", "contract parse selfcheck"},
        {"category", "selfcheck"},
        {"version", "1.0"},
        {"input_schema_ref", "docs/contracts/command-query-event-envelope.md#command-envelope"},
        {"output_schema_ref", "docs/contracts/command-query-event-envelope.md#command-envelope"},
        {"required_permissions", nlohmann::json::array({"read_world_state"})},
        {"audit_level", "basic"},
        {"policy_tags", nlohmann::json::array()},
        {"capability_refs", nlohmann::json::array()},
        {"storage_profile", nlohmann::json::object()},
        {"side_effect_profile", nlohmann::json::array()},
        {"execution_modes", nlohmann::json::array({"manual"})},
        {"env_requirements", nlohmann::json::array()},
        {"ui_hints", nlohmann::json::object()},
        {"documentation_ref", "docs/contracts/capability-plane.md"},
        {"examples_ref", "docs/contracts/capability-plane.md"},
    };

    std::string parse_error;

    auto expect_descriptor_parse_failure = [&](nlohmann::json payload,
                                               std::string_view expected_fragment,
                                               std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseCapabilityDescriptor(payload, &descriptor, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    auto missing_provider_kind = descriptor_base;
    missing_provider_kind.erase("provider_kind");
    if (!expect_descriptor_parse_failure(missing_provider_kind, "provider_kind missing", "provider_kind missing"))
    {
      return false;
    }

    auto empty_provider_kind = descriptor_base;
    empty_provider_kind["provider_kind"] = "";
    if (!expect_descriptor_parse_failure(empty_provider_kind, "provider_kind empty", "provider_kind empty"))
    {
      return false;
    }

    auto invalid_provider_kind = descriptor_base;
    invalid_provider_kind["provider_kind"] = "invalid_kind";
    if (!expect_descriptor_parse_failure(invalid_provider_kind, "provider_kind invalid", "provider_kind invalid"))
    {
      return false;
    }

    auto missing_deprecation_status = descriptor_base;
    missing_deprecation_status.erase("deprecation_status");
    parse_error.clear();
    if (!aw::engine::contracts::ParseCapabilityDescriptor(missing_deprecation_status, &descriptor, &parse_error))
    {
      return fail("deprecation_status missing should default at boundary");
    }
    if (descriptor.deprecation_status != aw::engine::contracts::DeprecationStatus::kActive)
    {
      return fail("deprecation_status missing did not default to active");
    }

    auto empty_deprecation_status = descriptor_base;
    empty_deprecation_status["deprecation_status"] = "";
    if (!expect_descriptor_parse_failure(empty_deprecation_status, "deprecation_status empty", "deprecation_status empty"))
    {
      return false;
    }

    auto invalid_deprecation_status = descriptor_base;
    invalid_deprecation_status["deprecation_status"] = "deprecated_soon";
    if (!expect_descriptor_parse_failure(invalid_deprecation_status, "deprecation_status invalid", "deprecation_status invalid"))
    {
      return false;
    }

    aw::engine::contracts::CapabilityStorageProfile storage_profile;
    parse_error.clear();
    if (!aw::engine::contracts::ParseCapabilityStorageProfile(nlohmann::json::object(), &storage_profile, &parse_error))
    {
      return fail("storage_profile object should parse with defaults");
    }
    if (storage_profile.persistence_mode != aw::engine::contracts::PersistenceMode::kNone)
    {
      return fail("storage_profile.persistence_mode missing did not default to none");
    }

    parse_error.clear();
    if (aw::engine::contracts::ParseCapabilityStorageProfile(
            nlohmann::json{{"persistence_mode", ""}},
            &storage_profile,
            &parse_error) ||
        parse_error.find("storage_profile.persistence_mode empty") == std::string::npos)
    {
      return fail("storage_profile.persistence_mode empty should fail");
    }

    parse_error.clear();
    if (aw::engine::contracts::ParseCapabilityStorageProfile(
            nlohmann::json{{"gc_behavior", "bad_value"}},
            &storage_profile,
            &parse_error) ||
        parse_error.find("storage_profile.gc_behavior invalid") == std::string::npos)
    {
      return fail("storage_profile.gc_behavior invalid should fail");
    }

    aw::engine::contracts::DiscoveryWarning warning;
    auto expect_warning_parse_failure = [&](const nlohmann::json &payload,
                                            std::string_view expected_fragment,
                                            std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseDiscoveryWarning(payload, &warning, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    if (!expect_warning_parse_failure(
            nlohmann::json{{"severity", "info"}, {"count", 1}},
            "warning.code missing",
            "warning.code missing"))
    {
      return false;
    }

    if (!expect_warning_parse_failure(
            nlohmann::json{{"code", ""}, {"severity", "info"}, {"count", 1}},
            "warning.code empty",
            "warning.code empty"))
    {
      return false;
    }

    if (!expect_warning_parse_failure(
            nlohmann::json{{"code", "plugin.permission.denied"}, {"severity", "info"}, {"count", 1}},
            "warning.code invalid",
            "warning.code invalid"))
    {
      return false;
    }

    parse_error.clear();
    if (!aw::engine::contracts::ParseDiscoveryWarning(
            nlohmann::json{{"code", "plugin.permission_blocked"}, {"severity", "info"}, {"count", 1}},
            &warning,
            &parse_error))
    {
      return fail("canonical warning payload should parse");
    }
    if (warning.message != "Some plugin surfaces were filtered by policy.")
    {
      return fail("warning message was not canonicalized from warning code");
    }
    parse_error.clear();
    if (!aw::engine::contracts::ParseDiscoveryWarning(
            nlohmann::json{{"code", "plugin.permission_blocked"},
                           {"severity", "info"},
                           {"count", 1},
                           {"hint", nullptr}},
            &warning,
            &parse_error))
    {
      return fail("warning.hint null should parse as missing optional hint");
    }
    if (warning.hint.has_value())
    {
      return fail("warning.hint null should normalize to empty optional hint");
    }

    if (!expect_warning_parse_failure(
            nlohmann::json{{"code", "plugin.permission_blocked"}, {"message", "custom"}, {"severity", "info"}, {"count", 1}},
            "warning.message invalid",
            "warning.message mismatch"))
    {
      return false;
    }

    if (!expect_warning_parse_failure(
            nlohmann::json{{"code", "plugin.permission_blocked"}, {"severity", ""}, {"count", 1}},
            "warning.severity empty",
            "warning.severity empty"))
    {
      return false;
    }

    if (!expect_warning_parse_failure(
            nlohmann::json{{"code", "plugin.permission_blocked"},
                           {"severity", "info"},
                           {"count", 1},
                           {"subject_refs", nlohmann::json::array({"plugin.a", 7})}},
            "warning.subject_refs invalid",
            "warning.subject_refs invalid"))
    {
      return false;
    }

    aw::engine::contracts::DiscoveryReport discovery_report;
    auto expect_report_parse_failure = [&](const nlohmann::json &payload,
                                           std::string_view expected_fragment,
                                           std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseDiscoveryReport(payload, &discovery_report, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    if (!expect_report_parse_failure(
            nlohmann::json{{"summary_tags", nlohmann::json::array()}},
            "discovery report subject_kind missing",
            "subject_kind missing"))
    {
      return false;
    }

    const nlohmann::json canonical_warning = {
        {"code", "plugin.permission_blocked"},
        {"severity", "info"},
        {"count", 1},
    };

    parse_error.clear();
    if (!aw::engine::contracts::ParseDiscoveryReport(
            nlohmann::json{{"subject_kind", "plugin"},
                           {"summary_tags", nlohmann::json::array({"policy_filtered", "settings_normalized", "policy_filtered"})},
                           {"warnings", nlohmann::json::array({canonical_warning})},
                           {"subject_specific", nlohmann::json::object()}},
            &discovery_report,
            &parse_error))
    {
      return fail("canonical discovery report should parse");
    }
    if (discovery_report.summary_tags.size() != 2)
    {
      return fail("discovery summary tags were not canonicalized and deduplicated");
    }

    if (!expect_report_parse_failure(
            nlohmann::json{{"subject_kind", "plugin"},
                           {"summary_tags", nlohmann::json::array({"policy_filtered", "unknown_tag"})}},
            "summary_tags[1] invalid",
            "summary tag invalid"))
    {
      return false;
    }

    if (aw::engine::contracts::CanonicalExecutionModeBucketKey("Assisted-Flow") != "assisted_flow")
    {
      return fail("CanonicalExecutionModeBucketKey did not normalize expected value");
    }
    if (aw::engine::contracts::CanonicalSideEffectBucketKey("") != "unknown")
    {
      return fail("CanonicalSideEffectBucketKey did not normalize empty value to unknown");
    }

    std::error_code ec;
    auto repo_root = std::filesystem::current_path(ec);
    bool found_repo_root = false;
    for (int depth = 0; depth < 8; ++depth)
    {
      if (std::filesystem::exists(repo_root / "CMakeLists.txt", ec) &&
          std::filesystem::exists(repo_root / "engine", ec))
      {
        found_repo_root = true;
        break;
      }
      if (!repo_root.has_parent_path())
      {
        break;
      }
      repo_root = repo_root.parent_path();
    }
    if (!found_repo_root)
    {
      return fail("failed to locate repository root for contract literal guard scan");
    }

    const std::vector<std::string> banned_literals = {
        "\"policy_filtered\"",
        "\"settings_read_denied\"",
        "\"settings_normalized\"",
        "\"capability.policy_filtered\"",
        "\"plugin.permission_blocked\"",
        "\"plugin.settings_read_denied\"",
        "\"plugin.settings_normalized\"",
    };

    const std::vector<std::filesystem::path> scan_roots = {
        repo_root / "engine" / "app",
        repo_root / "engine" / "policy",
        repo_root / "engine" / "runtime",
    };

    size_t scanned_files = 0;
    std::vector<std::string> violations;

    for (const auto &scan_root : scan_roots)
    {
      if (!std::filesystem::exists(scan_root, ec))
      {
        continue;
      }
      for (std::filesystem::recursive_directory_iterator it(scan_root, ec), end;
           it != end;
           it.increment(ec))
      {
        if (ec)
        {
          return fail("contract literal guard scan failed to walk source tree");
        }
        if (!it->is_regular_file(ec))
        {
          continue;
        }
        const auto ext = it->path().extension().string();
        if (ext != ".cc" && ext != ".h")
        {
          continue;
        }

        ++scanned_files;
        std::ifstream in(it->path(), std::ios::binary);
        if (!in.is_open())
        {
          return fail("contract literal guard scan failed to read source file: " + it->path().string());
        }
        const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

        for (const auto &token : banned_literals)
        {
          if (content.find(token) != std::string::npos)
          {
            violations.push_back(it->path().string() + " contains banned literal token " + token);
          }
        }

        std::istringstream lines(content);
        std::string line;
        int line_no = 0;
        while (std::getline(lines, line))
        {
          ++line_no;
          if (line.find("summary_tags.push_back(") != std::string::npos)
          {
            violations.push_back(it->path().string() + ":" + std::to_string(line_no) + " uses summary_tags.push_back outside helper");
          }
          if (line.find("DiscoveryWarning{") != std::string::npos)
          {
            violations.push_back(it->path().string() + ":" + std::to_string(line_no) + " builds DiscoveryWarning directly");
          }
          if (line.find("execution_mode_buckets[") != std::string::npos &&
              line.find("CanonicalExecutionModeBucketKey(") == std::string::npos)
          {
            violations.push_back(it->path().string() + ":" + std::to_string(line_no) + " uses execution_mode bucket without canonical helper");
          }
          if (line.find("side_effect_buckets[") != std::string::npos &&
              line.find("CanonicalSideEffectBucketKey(") == std::string::npos)
          {
            violations.push_back(it->path().string() + ":" + std::to_string(line_no) + " uses side_effect bucket without canonical helper");
          }
          if (line.find("deprecation_status_buckets[") != std::string::npos &&
              line.find("DeprecationStatusToString(") == std::string::npos)
          {
            violations.push_back(it->path().string() + ":" + std::to_string(line_no) + " uses deprecation status bucket without canonical helper");
          }
        }
      }
    }

    if (!violations.empty())
    {
      return fail("contract literal guard scan found violations: " + violations.front());
    }

    std::string report_text;
    report_text += "contract_semantics_selfcheck=PASS\n";
    report_text += "descriptor_semantics=PASS\n";
    report_text += "discovery_semantics=PASS\n";
    report_text += "canonical_bucket_keys=PASS\n";
    report_text += "literal_guard_scan=PASS\n";
    report_text += "scanned_files=" + std::to_string(scanned_files) + "\n";
    report_text += "violations=0\n";
    if (report)
    {
      *report = report_text;
    }
    WriteReport(out_dir, "contract_semantics_selfcheck.txt", report_text);
    return true;
  }

} // namespace aw::runner::core

int main(int argc, char *argv[])
{
  const auto args = aw::runner::core::ParseArgs(argc, argv);
  if (!args.ok)
  {
    printf("Error: %s\n", args.error.c_str());
    aw::runner::core::PrintUsage();
    return 2;
  }

  std::string report;
  std::string error;
  bool ok = false;
  const char *ok_label = "";
  const char *fail_label = "";

  if (args.headless_shell_selfcheck)
  {
    ok = aw::runner::core::RunHeadlessShellSelfcheck(args.out_dir, &report, &error);
    ok_label = "HEADLESS SHELL SELFCHECK OK";
    fail_label = "HEADLESS SHELL SELFCHECK FAIL";
  }
  else if (args.plugin_selfcheck)
  {
    ok = aw::runner::core::RunPluginSelfcheck(args.out_dir, &report, &error);
    ok_label = "PLUGIN SELFCHECK OK";
    fail_label = "PLUGIN SELFCHECK FAIL";
  }
  else if (args.capability_registry_selfcheck)
  {
    ok = aw::runner::core::RunCapabilityRegistrySelfcheck(args.out_dir, &report, &error);
    ok_label = "CAPABILITY REGISTRY SELFCHECK OK";
    fail_label = "CAPABILITY REGISTRY SELFCHECK FAIL";
  }
  else if (args.policy_decision_selfcheck)
  {
    ok = aw::runner::core::RunPolicyDecisionSelfcheck(args.out_dir, &report, &error);
    ok_label = "POLICY DECISION SELFCHECK OK";
    fail_label = "POLICY DECISION SELFCHECK FAIL";
  }
  else if (args.storage_gc_selfcheck)
  {
    ok = aw::runner::core::RunStorageGcSelfcheck(args.out_dir, &report, &error);
    ok_label = "STORAGE GC SELFCHECK OK";
    fail_label = "STORAGE GC SELFCHECK FAIL";
  }
  else if (args.env_isolation_selfcheck)
  {
    ok = aw::runner::core::RunEnvIsolationSelfcheck(args.out_dir, &report, &error);
    ok_label = "ENV ISOLATION SELFCHECK OK";
    fail_label = "ENV ISOLATION SELFCHECK FAIL";
  }
  else if (args.world_state_selfcheck)
  {
    ok = aw::runner::shared::RunWorldStateSelfcheck(args.out_dir, &report, &error);
    ok_label = "WORLD STATE SELFCHECK OK";
    fail_label = "WORLD STATE SELFCHECK FAIL";
  }
  else if (args.world_events_selfcheck)
  {
    ok = aw::runner::shared::RunWorldEventsSelfcheck(args.out_dir, &report, &error);
    ok_label = "WORLD EVENTS SELFCHECK OK";
    fail_label = "WORLD EVENTS SELFCHECK FAIL";
  }
  else if (args.share_selfcheck)
  {
    ok = aw::runner::shared::RunShareSelfcheck(args.out_dir, &report, &error);
    ok_label = "SHARE SELFCHECK OK";
    fail_label = "SHARE SELFCHECK FAIL";
  }
  else if (args.snapshot_selfcheck)
  {
    ok = aw::runner::shared::RunSnapshotSelfcheck(args.out_dir, &report, &error);
    ok_label = "SNAPSHOT SELFCHECK OK";
    fail_label = "SNAPSHOT SELFCHECK FAIL";
  }
  else if (args.contract_semantics_selfcheck)
  {
    ok = aw::runner::core::RunContractSemanticsSelfcheck(args.out_dir, &report, &error);
    ok_label = "CONTRACT SEMANTICS SELFCHECK OK";
    fail_label = "CONTRACT SEMANTICS SELFCHECK FAIL";
  }

  if (!report.empty())
  {
    printf("%s\n", report.c_str());
  }
  if (!ok)
  {
    printf("%s: %s\n", fail_label, error.c_str());
    return 1;
  }
  printf("%s\n", ok_label);
  return 0;
}
