#include "adapters/rebuild_wizard.h"

namespace aw::adapters {

nlohmann::json RebuildWizard::ToJson(const RebuildRequest& req) const {
  nlohmann::json out = nlohmann::json{
      {"adapter_id", req.adapter_id},
      {"element_name", req.element_name},
      {"reason", req.reason},
      {"candidates", req.candidates},
  };
  if (req.reason_detail.is_object() && !req.reason_detail.empty()) {
    out["reason_detail"] = req.reason_detail;
  }
  nlohmann::json recs = nlohmann::json::array();
  for (const auto& rec : req.recommendations) {
    recs.push_back({
        {"element_id", rec.candidate.element_id},
        {"role", rec.candidate.role},
        {"name", rec.candidate.name},
        {"kind", rec.candidate.kind},
        {"risk_tags", rec.candidate.risk_tags},
        {"score_total", rec.score_total},
        {"score_role", rec.score_role},
        {"score_name", rec.score_name},
    });
  }
  out["recommendations"] = recs;
  return out;
}

}  // namespace aw::adapters
