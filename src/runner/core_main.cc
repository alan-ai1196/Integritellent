#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../../shells/headless-shell/headless_live_browser_host.h"
#include "../../shells/headless-shell/headless_shell_services.h"
#include "app/live_browser_manager.h"
#include "integrations/plugin_runtime.h"
#include "integrations/storage_governance.h"
#include "policy/policy_decision.h"
#include "policy/policy_subject_descriptor.h"
#include "runtime/capability_registry.h"
#include "util/fs.h"

namespace aw::runner::core
{
  struct Args
  {
    bool headless_shell_selfcheck = false;
    bool plugin_selfcheck = false;
    bool capability_registry_selfcheck = false;
    bool policy_decision_selfcheck = false;
    bool storage_gc_selfcheck = false;
    std::optional<std::filesystem::path> out_dir;
    bool ok = true;
    std::string error;
  };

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

  Args ParseArgs(int argc, wchar_t *argv[])
  {
    Args out;
    for (int index = 1; index < argc; ++index)
    {
      std::wstring_view arg(argv[index]);
      if (arg == L"--headless-shell-selfcheck")
      {
        out.headless_shell_selfcheck = true;
      }
      else if (arg == L"--plugin-selfcheck")
      {
        out.plugin_selfcheck = true;
      }
      else if (arg == L"--capability-registry-selfcheck")
      {
        out.capability_registry_selfcheck = true;
      }
      else if (arg == L"--policy-decision-selfcheck")
      {
        out.policy_decision_selfcheck = true;
      }
      else if (arg == L"--storage-gc-selfcheck")
      {
        out.storage_gc_selfcheck = true;
      }
      else if (arg.rfind(L"--out-dir=", 0) == 0)
      {
        out.out_dir = std::filesystem::path(arg.substr(10));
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
                         static_cast<int>(out.storage_gc_selfcheck);
    if (selected != 1)
    {
      out.ok = false;
      out.error = "select exactly one selfcheck";
    }
    return out;
  }

  void PrintUsage()
  {
    printf("Usage: IntegritellentRunner [--headless-shell-selfcheck | --plugin-selfcheck | --capability-registry-selfcheck | --policy-decision-selfcheck | --storage-gc-selfcheck] [--out-dir=PATH]\n");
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
    auto missing_permission = aw::engine::policy::EvaluatePolicyDecision(
        make_descriptor("selfcheck.missing_permission",
                        {"modify_workspace"},
                        "basic",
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
                        "required",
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
                        "basic",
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
      if (!integrations::ApplyStorageGcPlan(plan, false, &deleted_entries, &freed_bytes, &gc_err))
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

} // namespace aw::runner::core

int wmain(int argc, wchar_t *argv[])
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
