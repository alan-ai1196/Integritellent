#include "app/storage_governance_query.h"

#include "integrations/storage_governance.h"
#include "util/fs.h"

namespace aw
{

  IpcResponse BuildStorageGovernanceQueryResponse(const StorageGovernanceQueryDeps &deps)
  {
    const auto settings = deps.load_ui_settings ? deps.load_ui_settings(nullptr) : nlohmann::json::object();
    const auto cfg = integrations::ParseStorageQuotaConfig(settings);
    const auto appdata_dir = util::GetAppDataDir();
    const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

    nlohmann::json resp;
    resp["ok"] = true;
    resp["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
    resp["usage"] = deps.build_storage_usage_json ? deps.build_storage_usage_json(appdata_dir) : nlohmann::json::object();
    resp["over_quota"] = plan.over_quota;
    resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
    resp["degraded_mode"] = cfg.degraded_mode;
    resp["candidates"] = nlohmann::json::array();
    for (const auto &candidate : plan.candidates)
    {
      resp["candidates"].push_back(nlohmann::json{
          {"category", candidate.category},
          {"path", util::PathToUtf8(candidate.path)},
          {"bytes", static_cast<int64_t>(candidate.bytes)},
      });
    }
    return OkResponse(resp);
  }

} // namespace aw
