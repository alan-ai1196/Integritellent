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
#include "runner-common/storage_gc_selfcheck.h"
#include "runner-common/env_isolation_selfcheck.h"
#include "runner-common/agent_audit_selfcheck.h"
#include "runner-common/collab_selfcheck.h"
#include "runner-common/registry_policy_selfchecks.h"
#include "contracts/asset_manifest.h"
#include "contracts/capability_descriptor.h"
#include "contracts/discovery_report.h"
#include "contracts/template_release_manifest.h"
#include "contracts/template_registry_entry.h"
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
    bool agent_audit_selfcheck = false;
    bool collab_selfcheck = false;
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
      else if (arg == "--agent-audit-selfcheck")
      {
        out.agent_audit_selfcheck = true;
      }
      else if (arg == "--collab-selfcheck")
      {
        out.collab_selfcheck = true;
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
                         static_cast<int>(out.agent_audit_selfcheck) +
                         static_cast<int>(out.collab_selfcheck) +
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
    printf("Usage: IntegritellentRunner [--headless-shell-selfcheck | --plugin-selfcheck | --capability-registry-selfcheck | --policy-decision-selfcheck | --agent-audit-selfcheck | --collab-selfcheck | --storage-gc-selfcheck | --env-isolation-selfcheck | --world-state-selfcheck | --world-events-selfcheck | --share-selfcheck | --snapshot-selfcheck | --contract-semantics-selfcheck] [--out-dir=PATH]\n");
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
    return aw::runner::shared::RunPluginSelfcheck(out_dir, report, error);
  }

  bool RunCapabilityRegistrySelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                      std::string *report,
                                      std::string *error)
  {
    return aw::runner::shared::RunCapabilityRegistrySelfcheck(out_dir, report, error);
  }

  bool RunPolicyDecisionSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                  std::string *report,
                                  std::string *error)
  {
    return aw::runner::shared::RunPolicyDecisionSelfcheck(out_dir, report, error);
  }

  bool RunAgentAuditSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                              std::string *report,
                              std::string *error)
  {
    return aw::runner::shared::RunAgentAuditSelfcheck(out_dir, report, error);
  }

  bool RunCollabSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                          std::string *report,
                          std::string *error)
  {
    return aw::runner::shared::RunCollabSelfcheck(out_dir, report, error);
  }

  bool RunStorageGcSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                             std::string *report,
                             std::string *error)
  {
    return aw::runner::shared::RunStorageGcSelfcheck(out_dir, report, error);
  }

  bool RunEnvIsolationSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                                std::string *report,
                                std::string *error)
  {
    return aw::runner::shared::RunEnvIsolationSelfcheck(out_dir, report, error);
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

    aw::engine::contracts::AssetManifest asset_manifest;
    auto asset_manifest_base = nlohmann::json{
        {"manifest_version", "1.0"},
        {"asset_id", "graph.asset.selfcheck"},
        {"asset_kind", "graph"},
        {"display_name", "Asset Manifest Selfcheck"},
        {"lifecycle_state", "draft"},
        {"lineage", nlohmann::json{
                        {"asset_id", "graph.asset.selfcheck"},
                        {"branch_id", "main"},
                        {"revision_id", "rev_001"},
                        {"parent_revision_ids", nlohmann::json::array()},
                    }},
        {"structure_ref", "workspace_snapshot:rev_001"},
        {"template_promotion_state", "none"},
        {"capability_refs", nlohmann::json::array({"builtin.workspace.query"})},
        {"policy_refs", nlohmann::json::array({"policy.default.local-runtime"})},
        {"run_refs", nlohmann::json::array()},
        {"audit_refs", nlohmann::json::array()},
        {"tags", nlohmann::json::array({"selfcheck"})},
        {"narrative", nlohmann::json{
                          {"narrative_refs", nlohmann::json::array({"docs/assets/selfcheck.md"})},
                          {"notes_ref", "docs/assets/selfcheck-notes.md"},
                      }},
        {"metadata", nlohmann::json::object()},
        {"deprecation_status", "active"},
    };

    auto expect_asset_manifest_parse_failure = [&](const nlohmann::json &payload,
                                                   std::string_view expected_fragment,
                                                   std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseAssetManifest(payload, &asset_manifest, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    parse_error.clear();
    if (!aw::engine::contracts::ParseAssetManifest(asset_manifest_base, &asset_manifest, &parse_error))
    {
      return fail("canonical asset manifest payload should parse");
    }
    if (asset_manifest.template_promotion_state != aw::engine::contracts::TemplatePromotionState::kNone)
    {
      return fail("asset template_promotion_state parsed unexpectedly");
    }

    auto missing_asset_lifecycle = asset_manifest_base;
    missing_asset_lifecycle.erase("lifecycle_state");
    if (!expect_asset_manifest_parse_failure(missing_asset_lifecycle,
                                             "lifecycle_state missing",
                                             "asset lifecycle_state missing"))
    {
      return false;
    }

    auto invalid_asset_template_promotion = asset_manifest_base;
    invalid_asset_template_promotion["template_promotion_state"] = "queued";
    if (!expect_asset_manifest_parse_failure(invalid_asset_template_promotion,
                                             "template_promotion_state invalid",
                                             "asset template_promotion_state invalid"))
    {
      return false;
    }

    auto missing_lineage_revision = asset_manifest_base;
    missing_lineage_revision["lineage"].erase("revision_id");
    if (!expect_asset_manifest_parse_failure(missing_lineage_revision,
                                             "revision_id missing",
                                             "asset lineage.revision_id missing"))
    {
      return false;
    }

    auto invalid_narrative_refs = asset_manifest_base;
    invalid_narrative_refs["narrative"]["narrative_refs"] = nlohmann::json::array({"docs/assets/selfcheck.md", ""});
    if (!expect_asset_manifest_parse_failure(invalid_narrative_refs,
                                             "narrative_refs entries must be non-empty strings",
                                             "asset narrative_refs invalid"))
    {
      return false;
    }

    auto mismatched_asset_id = asset_manifest_base;
    mismatched_asset_id["lineage"]["asset_id"] = "graph.asset.other";
    if (!expect_asset_manifest_parse_failure(mismatched_asset_id,
                                             "asset_id must match lineage.asset_id",
                                             "asset lineage asset mismatch"))
    {
      return false;
    }

    aw::engine::contracts::TemplateReleaseManifest template_release_manifest;
    auto template_release_base = nlohmann::json{
        {"template_version", "0.2"},
        {"template_kind", "template_release_projection"},
        {"name", "Selfcheck Template Release"},
        {"tab_count", 2},
        {"pane_count", 2},
        {"template_promotion_state", "published"},
        {"source_workspace_ref", "workspace.selfcheck"},
        {"source_asset_ref", "graph.asset.selfcheck"},
        {"source_revision_ref", "graph.asset.selfcheck.rev-001"},
        {"narrative_refs", nlohmann::json::array({"README_share.md", "share_card.txt"})},
        {"readme_ref", "README_share.md"},
        {"share_card_ref", "share_card.txt"},
        {"included", nlohmann::json{
                         {"urls", false},
                         {"scroll", false},
                         {"screenshot", false},
                         {"mhtml", false},
                     }},
    };

    auto expect_template_release_parse_failure = [&](const nlohmann::json &payload,
                                                     std::string_view expected_fragment,
                                                     std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseTemplateReleaseManifest(payload, &template_release_manifest, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    parse_error.clear();
    if (!aw::engine::contracts::ParseTemplateReleaseManifest(template_release_base, &template_release_manifest, &parse_error))
    {
      return fail("canonical template release manifest payload should parse");
    }
    if (template_release_manifest.template_kind != "template_release_projection")
    {
      return fail("template release manifest template_kind parsed unexpectedly");
    }

    auto missing_template_promotion_state = template_release_base;
    missing_template_promotion_state.erase("template_promotion_state");
    if (!expect_template_release_parse_failure(missing_template_promotion_state,
                                               "template_promotion_state is required",
                                               "template release promotion state missing"))
    {
      return false;
    }

    auto invalid_template_kind = template_release_base;
    invalid_template_kind["template_kind"] = "template_bundle";
    if (!expect_template_release_parse_failure(invalid_template_kind,
                                               "template_kind is invalid",
                                               "template release kind invalid"))
    {
      return false;
    }

    auto invalid_template_narrative_refs = template_release_base;
    invalid_template_narrative_refs["narrative_refs"] = nlohmann::json::array({"README_share.md", ""});
    if (!expect_template_release_parse_failure(invalid_template_narrative_refs,
                                               "narrative_refs entries must be non-empty strings",
                                               "template release narrative refs invalid"))
    {
      return false;
    }

    auto missing_template_name = template_release_base;
    missing_template_name.erase("name");
    if (!expect_template_release_parse_failure(missing_template_name,
                                               "name missing",
                                               "template release name missing"))
    {
      return false;
    }

    auto invalid_template_tab_count = template_release_base;
    invalid_template_tab_count["tab_count"] = -1;
    if (!expect_template_release_parse_failure(invalid_template_tab_count,
                                               "tab_count must be non-negative integer",
                                               "template release tab_count invalid"))
    {
      return false;
    }

    aw::engine::contracts::TemplateRegistryEntry template_registry_entry;
    auto template_registry_entry_base = nlohmann::json{
        {"id", "getting-started"},
        {"name", "Getting Started"},
        {"description", "Built-in template registry entry selfcheck."},
        {"tab_count", 2},
        {"pane_count", 2},
        {"template_kind", "template_release_projection"},
        {"template_promotion_state", "published"},
        {"source_workspace_ref", "template.getting-started"},
        {"source_asset_ref", nullptr},
        {"source_revision_ref", nullptr},
        {"narrative_refs", nlohmann::json::array({"README_share.md", "share_card.txt"})},
        {"included", nlohmann::json{
                         {"urls", false},
                         {"scroll", false},
                         {"screenshot", false},
                         {"mhtml", false},
                     }},
        {"zip_path", "templates/getting-started/getting-started.integritellent-template.zip"},
        {"folder_path", "templates/getting-started"},
        {"readme_path", "templates/getting-started/README_share.md"},
        {"share_card_path", "templates/getting-started/share_card.txt"},
        {"source", "built_in"},
    };

    auto expect_template_registry_entry_parse_failure = [&](const nlohmann::json &payload,
                                                            std::string_view expected_fragment,
                                                            std::string_view label) -> bool
    {
      parse_error.clear();
      if (aw::engine::contracts::ParseTemplateRegistryEntry(payload, &template_registry_entry, &parse_error))
      {
        return fail(std::string(label) + " should fail");
      }
      if (parse_error.find(expected_fragment) == std::string::npos)
      {
        return fail(std::string(label) + " unexpected error: " + parse_error);
      }
      return true;
    };

    parse_error.clear();
    if (!aw::engine::contracts::ParseTemplateRegistryEntry(
            template_registry_entry_base,
            &template_registry_entry,
            &parse_error))
    {
      return fail("canonical template registry entry payload should parse");
    }

    auto missing_registry_entry_source = template_registry_entry_base;
    missing_registry_entry_source.erase("source");
    if (!expect_template_registry_entry_parse_failure(missing_registry_entry_source,
                                                      "source missing",
                                                      "template registry entry source missing"))
    {
      return false;
    }

    auto invalid_registry_entry_kind = template_registry_entry_base;
    invalid_registry_entry_kind["template_kind"] = "template_bundle";
    if (!expect_template_registry_entry_parse_failure(invalid_registry_entry_kind,
                                                      "template_kind is invalid",
                                                      "template registry entry kind invalid"))
    {
      return false;
    }

    auto invalid_registry_entry_narrative_refs = template_registry_entry_base;
    invalid_registry_entry_narrative_refs["narrative_refs"] = nlohmann::json::array({"README_share.md", ""});
    if (!expect_template_registry_entry_parse_failure(invalid_registry_entry_narrative_refs,
                                                      "narrative_refs entries must be non-empty strings",
                                                      "template registry entry narrative refs invalid"))
    {
      return false;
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
  else if (args.agent_audit_selfcheck)
  {
    ok = aw::runner::core::RunAgentAuditSelfcheck(args.out_dir, &report, &error);
    ok_label = "AGENT AUDIT SELFCHECK OK";
    fail_label = "AGENT AUDIT SELFCHECK FAIL";
  }
  else if (args.collab_selfcheck)
  {
    ok = aw::runner::core::RunCollabSelfcheck(args.out_dir, &report, &error);
    ok_label = "COLLAB SELFCHECK OK";
    fail_label = "COLLAB SELFCHECK FAIL";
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
