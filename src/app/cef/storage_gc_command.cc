#include "app/cef/storage_gc_command.h"

#include "integrations/storage_governance.h"
#include "util/fs.h"

namespace aw
{

  IpcResponse BuildStorageGcCommandResponse(const nlohmann::json &input,
                                            const StorageGcCommandDeps &deps)
  {
    const bool approve = input.value("approve", false);
    const bool ignore = input.value("ignore", false);
    auto settings = deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
    auto cfg = integrations::ParseStorageQuotaConfig(settings);
    const auto appdata_dir = util::GetAppDataDir();
    const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

    nlohmann::json resp;
    resp["ok"] = true;
    resp["over_quota"] = plan.over_quota;
    resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
    resp["applied"] = false;
    resp["ignored"] = false;

    if (ignore)
    {
      cfg.degraded_mode = true;
      settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
      std::string write_err;
      if (!deps.write_ui_settings || !deps.write_ui_settings(settings, &write_err))
      {
        return ErrorResponse(500, write_err.empty() ? "failed to persist storage settings" : write_err);
      }
      resp["ignored"] = true;
      resp["degraded_mode"] = true;
      return OkResponse(resp);
    }

    if (approve && plan.over_quota)
    {
      size_t deleted_entries = 0;
      uint64_t freed_bytes = 0;
      std::string gc_err;
      const bool prefer_recycle_bin =
#ifdef _WIN32
          true;
#else
          false;
#endif
      if (!integrations::ApplyStorageGcPlan(
              plan, prefer_recycle_bin, &deleted_entries, &freed_bytes, &gc_err))
      {
        return ErrorResponse(500, gc_err.empty() ? "gc failed" : gc_err);
      }
      resp["applied"] = true;
      resp["deleted_entries"] = static_cast<int64_t>(deleted_entries);
      resp["freed_bytes"] = static_cast<int64_t>(freed_bytes);
    }

    const auto usage_after = integrations::ComputeStorageUsage(appdata_dir);
    if (usage_after.total_bytes > cfg.global_limit_bytes)
    {
      cfg.degraded_mode = true;
    }
    settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
    std::string write_err;
    if (!deps.write_ui_settings || !deps.write_ui_settings(settings, &write_err))
    {
      return ErrorResponse(500, write_err.empty() ? "failed to persist storage settings" : write_err);
    }
    resp["degraded_mode"] = cfg.degraded_mode;
    resp["usage"] = deps.build_storage_usage_json ? deps.build_storage_usage_json(appdata_dir) : nlohmann::json::object();
    return OkResponse(resp);
  }

} // namespace aw
