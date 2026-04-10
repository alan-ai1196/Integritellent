#include "runner-common/selfcheck_projection_support.h"

#include <atomic>

#include "util/hash.h"
#include "util/json_canon.h"

namespace aw::runner::shared
{
  std::string NewSelfcheckTabId(const std::string &workspace_id,
                                const std::string &seed)
  {
    static std::atomic<uint64_t> g_selfcheck_tab_seq{1};
    return "tab_" + aw::util::StableHashHex(
                        workspace_id + ":" + seed + ":" +
                        std::to_string(g_selfcheck_tab_seq.fetch_add(1)));
  }

  std::optional<std::string> ReadPropText(const aw::store::PropertyMap &props,
                                          const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_string())
      {
        return parsed.get<std::string>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

  std::optional<int64_t> ReadPropInt64(const aw::store::PropertyMap &props,
                                       const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_number_integer())
      {
        return parsed.get<int64_t>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

  std::optional<bool> ReadPropBool(const aw::store::PropertyMap &props,
                                   const std::string &key)
  {
    const auto it = props.find(key);
    if (it == props.end())
    {
      return std::nullopt;
    }
    try
    {
      const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
      if (parsed.is_boolean())
      {
        return parsed.get<bool>();
      }
    }
    catch (...)
    {
    }
    return std::nullopt;
  }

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
                                     const std::optional<std::string> &tab_id_override)
  {
    if (!out)
    {
      if (error)
      {
        *error = "selfcheck pane projection output is null";
      }
      return false;
    }

    SelfcheckPaneProjection projection;
    projection.tab_id = tab_id_override.value_or(NewSelfcheckTabId(workspace_id, seed));
    projection.workspace_id = workspace_id;
    projection.title_last = title;
    projection.url_last = url;
    projection.color = color;
    projection.resume_state = resume_state.empty() ? "unloaded" : resume_state;
    projection.last_scroll_json = last_scroll_json;
    projection.offline_artifacts_json = offline_artifacts_json;

    if (!api.CreateDesktopNode(workspace_id,
                               "pane",
                               "open",
                               title.empty() ? std::nullopt : std::optional<std::string>(title),
                               url.empty() ? std::nullopt : std::optional<std::string>(url),
                               std::nullopt,
                               color.empty() ? std::nullopt : std::optional<std::string>(color),
                               false,
                               std::optional<std::string>(projection.resume_state),
                               last_scroll_json,
                               offline_artifacts_json,
                               std::nullopt,
                               x,
                               y,
                               w,
                               h,
                               z_index,
                               is_focused,
                               std::optional<std::string>(projection.tab_id),
                               &projection.pane,
                               error))
    {
      return false;
    }

    *out = std::move(projection);
    return true;
  }

  nlohmann::json BuildPaneSelfcheckPayload(const SelfcheckPaneProjection &projection)
  {
    nlohmann::json payload;
    payload["snapshot_version"] = "0.2";
    payload["kind"] = "manual";
    payload["reason"] = "manual_freeze";
    payload["scope"] = "pane";
    payload["scope_id"] = projection.pane.node_id;
    payload["pane"] = nlohmann::json{
        {"pane_id", projection.pane.node_id},
        {"workspace_id", projection.workspace_id},
        {"tab_id", projection.tab_id},
        {"x", projection.pane.x},
        {"y", projection.pane.y},
        {"w", projection.pane.w},
        {"h", projection.pane.h},
        {"z_index", projection.pane.z_index},
        {"is_focused", projection.pane.is_focused}};
    payload["tab"] = nlohmann::json{
        {"tab_id", projection.tab_id},
        {"title_last", projection.title_last},
        {"url_last", projection.url_last},
        {"color", projection.color},
        {"resume_state", projection.resume_state},
        {"last_scroll", projection.last_scroll_json
                            ? aw::util::ParseJsonStrict(*projection.last_scroll_json)
                            : nlohmann::json::object()},
        {"offline_artifacts", projection.offline_artifacts_json
                                  ? aw::util::ParseJsonStrict(*projection.offline_artifacts_json)
                                  : nlohmann::json::object()}};
    return payload;
  }

} // namespace aw::runner::shared
