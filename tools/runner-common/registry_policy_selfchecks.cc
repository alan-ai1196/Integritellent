#include "runner-common/registry_policy_selfchecks.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "contracts/capability_descriptor.h"
#include "integrations/plugin_runtime.h"
#include "policy/policy_decision.h"
#include "runtime/capability_registry.h"
#include "runtime/command_registry.h"
#include "runtime/context_action_registry.h"
#include "runtime/settings_registry.h"
#include "util/fs.h"

namespace aw::runner::shared
{
  namespace
  {
    void WriteReportFile(const std::optional<std::filesystem::path> &out_dir,
                         const std::string &filename,
                         const std::string &contents)
    {
      if (!out_dir)
      {
        return;
      }

      try
      {
        aw::util::EnsureDir(*out_dir);
        std::ofstream out(*out_dir / filename, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
          return;
        }
        out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
      }
      catch (...)
      {
      }
    }
  } // namespace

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
      report_text += "settings_registry_size=" +
                     std::to_string(settings_registry.Find(sample_it->plugin_id).has_value() ? 1 : 0) + "\n";
      if (report)
      {
        *report = report_text;
      }
      WriteReportFile(out_dir, "plugin_selfcheck.txt", report_text);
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
    WriteReportFile(out_dir, "capability_registry_selfcheck.txt", report_text);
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
    WriteReportFile(out_dir, "policy_decision_selfcheck.txt", report_text);
    return true;
  }

} // namespace aw::runner::shared
