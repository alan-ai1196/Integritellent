#include "adapters/rebuild_wizard.h"

namespace aw::adapters {

nlohmann::json RebuildWizard::ToJson(const RebuildRequest& req) const {
  return nlohmann::json{
      {"adapter_id", req.adapter_id},
      {"element_name", req.element_name},
      {"reason", req.reason},
      {"candidates", req.candidates},
  };
}

}  // namespace aw::adapters

