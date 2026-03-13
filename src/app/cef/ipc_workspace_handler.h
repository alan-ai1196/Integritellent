#pragma once

#include <functional>
#include <optional>
#include <string>

#include "app/cef/ipc_handler_support.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"
#include "store/dtos.h"

namespace aw
{
  class MainWindow;

  struct WorkspaceHandlerDeps
  {
    MainWindow *main_window = nullptr;
    std::function<nlohmann::json()> load_ui_settings;
    std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings;
    std::function<int64_t()> now_unix_ms;
    std::function<std::string()> now_iso_utc;
    std::function<nlohmann::json()> build_workspace_layout_state;

    std::function<nlohmann::json(const store::WorkspaceRow &row)> workspace_row_to_json;
    std::function<nlohmann::json(const store::TabRow &row)> tab_row_to_json;
    std::function<nlohmann::json(const store::BlockWithProperties &row)> block_with_props_to_json;
    std::function<nlohmann::json(const store::LogEventIndexRow &row)> log_event_row_to_json;
    std::function<nlohmann::json(const store::BlockWithProperties &row)> run_summary_to_json;
    std::function<nlohmann::json(const store::SchemaRow &row)> schema_row_to_json;
    std::function<nlohmann::json(const store::ViewRow &row)> view_row_to_json;

    std::function<std::optional<store::QueryCursor>(const nlohmann::json &cursor, std::string *error)>
        parse_run_cursor;
    std::function<nlohmann::json(const store::QueryCursor &cursor)> run_cursor_to_json;
    std::function<std::optional<store::QueryCursor>(const nlohmann::json &cursor, std::string *error)>
        parse_view_cursor;
    std::function<nlohmann::json(const store::QueryCursor &cursor)> view_cursor_to_json;
    std::function<std::optional<store::LogEventQueryCursor>(const nlohmann::json &cursor, std::string *error)>
        parse_event_cursor;
    std::function<nlohmann::json(const store::LogEventQueryCursor &cursor)> event_cursor_to_json;
    std::function<bool(const nlohmann::json &input, store::PropertyMap *out, std::string *error)>
        parse_property_map;
  };

  bool HandleWorkspaceQuery(const std::string &method,
                            const nlohmann::json &params,
                            CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                            IpcAsyncDeps async_deps,
                            const WorkspaceHandlerDeps &deps);

} // namespace aw
