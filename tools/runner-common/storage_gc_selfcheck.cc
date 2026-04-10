#include "runner-common/storage_gc_selfcheck.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include "integrations/storage_governance.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw::runner::shared
{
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
      if (out_dir)
      {
        aw::util::EnsureDir(*out_dir);
        std::ofstream out(*out_dir / "storage_gc_selfcheck.txt", std::ios::binary | std::ios::trunc);
        out << report_text;
      }
      return true;
    }
    catch (const std::exception &e)
    {
      return fail(e.what());
    }
  }

} // namespace aw::runner::shared
