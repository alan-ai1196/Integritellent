#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"
#include "store/store_api.h"

namespace aw::runner::shared
{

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

std::optional<std::string> ReadPropText(const aw::store::PropertyMap &props,
                                        const std::string &key);
std::optional<int64_t> ReadPropInt64(const aw::store::PropertyMap &props,
                                     const std::string &key);
std::optional<bool> ReadPropBool(const aw::store::PropertyMap &props,
                                 const std::string &key);

std::string NewSelfcheckTabId(const std::string &workspace_id,
                              const std::string &seed);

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
                                   const std::optional<std::string> &tab_id_override = std::nullopt);

nlohmann::json BuildPaneSelfcheckPayload(const SelfcheckPaneProjection &projection);

} // namespace aw::runner::shared
