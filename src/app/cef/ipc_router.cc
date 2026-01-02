#include "app/cef/ipc_router.h"

#include <algorithm>
#include <functional>
#include <fstream>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <future>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "app/win/main_window.h"
#include "adapters/adapter_runtime.h"
#include "adapters/adapter_store.h"
#include "audit/action_log.h"
#include "bridge/snapshot.h"
#include "include/cef_task.h"
#include "integrations/log_indexer.h"
#include "integrations/log_indexer_service.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw {
namespace {

std::string NowIsoUtc() {
  using namespace std::chrono;
  const auto now = system_clock::now();
  const auto now_t = system_clock::to_time_t(now);

  std::tm tm{};
  gmtime_s(&tm, &now_t);

  char buf[32];
  strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

  const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
  char out[40];
  snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
  return out;
}

class LambdaTask final : public CefTask {
 public:
  explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
  void Execute() override { fn_(); }

 private:
  std::function<void()> fn_;
  IMPLEMENT_REFCOUNTING(LambdaTask);
};

void PostToUi(std::function<void()> fn) {
  CefPostTask(TID_UI, new LambdaTask(std::move(fn)));
}

void PostSuccess(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                 std::string payload) {
  PostToUi([callback, payload = std::move(payload)]() mutable {
    callback->Success(payload);
  });
}

void PostFailure(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                 int code,
                 std::string message) {
  PostToUi([callback, code, message = std::move(message)]() mutable {
    callback->Failure(code, message.c_str());
  });
}

struct IpcResponse {
  bool ok = false;
  int error_code = 500;
  std::string payload;
  std::string error;
};

IpcResponse OkResponse(const nlohmann::json& resp) {
  IpcResponse out;
  try {
    out.ok = true;
    out.payload = aw::util::DumpCanonical(resp);
    return out;
  } catch (const std::exception& e) {
    out.ok = false;
    out.error_code = 500;
    out.error = e.what();
    return out;
  }
}

IpcResponse ErrorResponse(int code, std::string message) {
  IpcResponse out;
  out.ok = false;
  out.error_code = code;
  out.error = std::move(message);
  return out;
}

void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                        std::future<IpcResponse> future) {
  std::thread([callback, future = std::move(future)]() mutable {
    IpcResponse resp;
    try {
      resp = future.get();
    } catch (const std::exception& e) {
      resp = ErrorResponse(500, e.what());
    }
    if (resp.ok) {
      PostSuccess(callback, std::move(resp.payload));
    } else {
      PostFailure(callback, resp.error_code, std::move(resp.error));
    }
  }).detach();
}

std::optional<nlohmann::json> ParseValueJson(const aw::store::PropertyValue& value) {
  try {
    return aw::util::ParseJsonStrict(value.value_json);
  } catch (...) {
    return std::nullopt;
  }
}

std::string PropertyString(const aw::store::PropertyMap& props, const char* key) {
  const auto it = props.find(key);
  if (it == props.end()) {
    return std::string();
  }
  if (auto parsed = ParseValueJson(it->second)) {
    if (parsed->is_string()) {
      return parsed->get<std::string>();
    }
  }
  return std::string();
}

std::optional<int64_t> PropertyInt64(const aw::store::PropertyMap& props, const char* key) {
  const auto it = props.find(key);
  if (it == props.end()) {
    return std::nullopt;
  }
  if (auto parsed = ParseValueJson(it->second)) {
    if (parsed->is_number_integer()) {
      return parsed->get<int64_t>();
    }
  }
  return std::nullopt;
}

nlohmann::json PropertyMapToJson(const aw::store::PropertyMap& props) {
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [key, value] : props) {
    out[key] = nlohmann::json{
        {"value_type", value.value_type},
        {"value_json", value.value_json},
    };
  }
  return out;
}

nlohmann::json BlockWithPropertiesToJson(const aw::store::BlockWithProperties& row) {
  nlohmann::json block;
  block["id"] = row.block.id;
  block["type"] = row.block.type;
  if (row.block.parent_id) {
    block["parent_id"] = *row.block.parent_id;
  } else {
    block["parent_id"] = nullptr;
  }
  block["created_at_ms"] = row.block.created_at_ms;
  block["updated_at_ms"] = row.block.updated_at_ms;

  nlohmann::json out;
  out["block"] = std::move(block);
  out["properties"] = PropertyMapToJson(row.properties);
  return out;
}

nlohmann::json RunSummaryToJson(const aw::store::BlockWithProperties& row) {
  nlohmann::json out;
  out["run_id"] = row.block.id;
  out["title"] = PropertyString(row.properties, "_title");
  out["status"] = PropertyString(row.properties, "_status");
  out["origin"] = PropertyString(row.properties, "_origin");
  out["url"] = PropertyString(row.properties, "_url");
  if (auto started = PropertyInt64(row.properties, "_started_at")) {
    out["started_at"] = *started;
  } else {
    out["started_at"] = nullptr;
  }
  if (auto ended = PropertyInt64(row.properties, "_ended_at")) {
    out["ended_at"] = *ended;
  } else {
    out["ended_at"] = nullptr;
  }
  out["updated_at"] = row.block.updated_at_ms;
  return out;
}

nlohmann::json LogEventRowToJson(const aw::store::LogEventIndexRow& row) {
  nlohmann::json out;
  out["event_id"] = row.event_id;
  out["source"] = row.source;
  out["file_path"] = row.file_path;
  out["file_offset"] = row.file_offset;
  out["byte_len"] = row.byte_len;
  out["payload_hash"] = row.payload_hash;
  out["ts_ms"] = row.ts_ms;
  out["event_type"] = row.event_type;
  if (row.run_id) {
    out["run_id"] = *row.run_id;
  } else {
    out["run_id"] = nullptr;
  }
  if (row.event_seq) {
    out["event_seq"] = *row.event_seq;
  } else {
    out["event_seq"] = nullptr;
  }
  if (row.summary) {
    out["summary"] = *row.summary;
  } else {
    out["summary"] = nullptr;
  }
  return out;
}

std::optional<aw::store::QueryCursor> ParseRunCursor(const nlohmann::json& cursor,
                                                     std::string* error) {
  if (!cursor.is_object()) {
    if (error) *error = "cursor must be an object";
    return std::nullopt;
  }
  if (!cursor.contains("updated_at_ms") || !cursor.contains("id")) {
    if (error) *error = "cursor requires updated_at_ms and id";
    return std::nullopt;
  }
  const auto& updated = cursor.at("updated_at_ms");
  const auto& id = cursor.at("id");
  if (!updated.is_number_integer() || !id.is_string()) {
    if (error) *error = "cursor has invalid fields";
    return std::nullopt;
  }
  return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
}

nlohmann::json RunCursorToJson(const aw::store::QueryCursor& cursor) {
  return nlohmann::json{
      {"updated_at_ms", cursor.updated_at_ms},
      {"id", cursor.id},
  };
}

std::optional<aw::store::QueryCursor> ParseViewCursor(const nlohmann::json& cursor,
                                                      std::string* error) {
  if (!cursor.is_object()) {
    if (error) *error = "cursor must be an object";
    return std::nullopt;
  }
  if (!cursor.contains("updated_at") || !cursor.contains("id")) {
    if (error) *error = "cursor requires updated_at and id";
    return std::nullopt;
  }
  const auto& updated = cursor.at("updated_at");
  const auto& id = cursor.at("id");
  if (!updated.is_number_integer() || !id.is_string()) {
    if (error) *error = "cursor has invalid fields";
    return std::nullopt;
  }
  return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
}

nlohmann::json ViewCursorToJson(const aw::store::QueryCursor& cursor) {
  return nlohmann::json{
      {"updated_at", cursor.updated_at_ms},
      {"id", cursor.id},
  };
}

std::optional<aw::store::LogEventQueryCursor> ParseEventCursor(
    const nlohmann::json& cursor,
    std::string* error) {
  if (!cursor.is_object()) {
    if (error) *error = "events_cursor must be an object";
    return std::nullopt;
  }
  if (!cursor.contains("ts_ms") || !cursor.contains("event_id")) {
    if (error) *error = "events_cursor requires ts_ms and event_id";
    return std::nullopt;
  }
  const auto& ts_ms = cursor.at("ts_ms");
  const auto& event_id = cursor.at("event_id");
  if (!ts_ms.is_number_integer() || !event_id.is_string()) {
    if (error) *error = "events_cursor has invalid fields";
    return std::nullopt;
  }
  return aw::store::LogEventQueryCursor{ts_ms.get<int64_t>(),
                                        event_id.get<std::string>()};
}

nlohmann::json EventCursorToJson(const aw::store::LogEventQueryCursor& cursor) {
  return nlohmann::json{
      {"ts_ms", cursor.ts_ms},
      {"event_id", cursor.event_id},
  };
}

nlohmann::json SchemaRowToJson(const aw::store::SchemaRow& row) {
  nlohmann::json out;
  out["schema_id"] = row.schema_id;
  if (row.name) {
    out["name"] = *row.name;
  } else {
    out["name"] = nullptr;
  }
  out["schema_json"] = row.schema_json;
  return out;
}

nlohmann::json ViewRowToJson(const aw::store::ViewRow& row) {
  nlohmann::json out;
  out["view_id"] = row.view_id;
  out["schema_id"] = row.schema_id;
  if (row.name) {
    out["name"] = *row.name;
  } else {
    out["name"] = nullptr;
  }
  out["view_type"] = row.view_type;
  out["view_json"] = row.view_json;
  return out;
}

bool ParsePropertyMap(const nlohmann::json& input, aw::store::PropertyMap* out,
                      std::string* error) {
  if (!out) {
    if (error) *error = "props output is null";
    return false;
  }
  out->clear();
  if (input.is_null()) {
    return true;
  }
  if (!input.is_object()) {
    if (error) *error = "props must be an object";
    return false;
  }
  for (const auto& item : input.items()) {
    const auto& value = item.value();
    if (!value.is_object()) {
      if (error) *error = "prop entry must be an object";
      return false;
    }
    if (!value.contains("value_type") || !value.at("value_type").is_string()) {
      if (error) *error = "prop missing value_type";
      return false;
    }
    if (!value.contains("value_json") || !value.at("value_json").is_string()) {
      if (error) *error = "prop missing value_json";
      return false;
    }
    aw::store::PropertyValue prop;
    prop.value_type = value.at("value_type").get<std::string>();
    prop.value_json = value.at("value_json").get<std::string>();
    out->emplace(item.key(), std::move(prop));
  }
  return true;
}

}  // namespace

IpcRouter::IpcRouter(MainWindow* main_window) : main_window_(main_window) {
  CefMessageRouterConfig config;
  router_ = CefMessageRouterBrowserSide::Create(config);
  router_->AddHandler(this, false);
}

bool IpcRouter::OnQuery(CefRefPtr<CefBrowser> /*browser*/,
                        CefRefPtr<CefFrame> /*frame*/,
                        int64_t /*query_id*/,
                        const CefString& request,
                        bool /*persistent*/,
                        CefRefPtr<Callback> callback) {
  try {
    const auto req = util::ParseJsonOrThrow(request.ToString());
    const auto method = req.value("method", "");
    const auto params = req.value("params", nlohmann::json::object());

    if (method == "ping") {
      nlohmann::json resp{{"ok", true}, {"version", "0.0.0"}, {"method", method}};
      callback->Success(resp.dump());
      return true;
    }

    if (method == "openUrl") {
      const auto url = params.value("url", "");
      if (url.empty()) {
        callback->Failure(400, "openUrl: missing params.url");
        return true;
      }
      main_window_->LoadUrlInWebPanel(url);
      callback->Success(nlohmann::json({{"ok", true}}).dump());
      return true;
    }

    if (method == "getSnapshot" || method == "listInteractables") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const std::string current_url = web->GetMainFrame()->GetURL().ToString();
      const std::string title = main_window_->web_title();

      devtools->Execute(
          "Accessibility.getFullAXTree", nlohmann::json::object(),
          [callback, method, current_url, title](bool ok, const nlohmann::json& payload,
                                                 const std::string& error) {
            if (!ok) {
              callback->Failure(500, error.c_str());
              return;
            }

            const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);
            nlohmann::json resp;
            resp["ok"] = true;
            resp["url"] = snapshot.url;
            resp["origin"] = snapshot.origin;
            resp["title"] = snapshot.title;
            resp["ax_tree_hash"] = snapshot.ax_tree_hash;
            if (method == "listInteractables") {
              resp["interactables"] = snapshot.interactables;
            } else {
              resp["snapshot"] = snapshot;
            }
            callback->Success(resp.dump());
          });
      return true;
    }

    if (method == "setSafeModeOverride") {
      const bool enabled = params.value("enabled", false);
      main_window_->risk_policy().safe_mode_override = enabled;
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", NowIsoUtc()},
          {"level", "audit"},
          {"kind", "safe_mode_override"},
          {"run_id", "ui"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", {{"enabled", enabled}}}});
      callback->Success(nlohmann::json({{"ok", true}, {"enabled", enabled}}).dump());
      return true;
    }

    if (method == "tailLogs") {
      const int max_lines = params.value("max_lines", 200);
      const auto filter = params.value("filter", "");
      const auto log_path = util::GetAppDataDir() / "logs" / "actions.jsonl";

      std::ifstream in(log_path, std::ios::in | std::ios::binary);
      nlohmann::json items = nlohmann::json::array();
      if (in.is_open()) {
        std::string line;
        std::vector<std::string> lines;
        while (std::getline(in, line)) {
          if (!filter.empty() && line.find(filter) == std::string::npos) {
            continue;
          }
          lines.push_back(line);
        }
        const int start = std::max(0, static_cast<int>(lines.size()) - max_lines);
        for (int i = start; i < static_cast<int>(lines.size()); i++) {
          try {
            items.push_back(util::ParseJsonOrThrow(lines[static_cast<size_t>(i)]));
          } catch (...) {
          }
        }
      }

      callback->Success(nlohmann::json({{"ok", true}, {"items", items}}).dump());
      return true;
    }

    if (method == "workspace.listSchemas") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      auto future = worker->Post([](aw::store::StoreApi& api) {
        std::vector<aw::store::SchemaRow> rows;
        std::string err;
        if (!api.ListSchemas(&rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListSchemas failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(SchemaRowToJson(row));
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.getSchema") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto schema_id = params.value("schema_id", "");
      if (schema_id.empty()) {
        callback->Failure(400, "workspace.getSchema: missing schema_id");
        return true;
      }
      auto future = worker->Post([schema_id](aw::store::StoreApi& api) {
        std::string err;
        const auto row = api.GetSchema(schema_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "schema not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["schema"] = SchemaRowToJson(*row);
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.listViews") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto schema_id = params.value("schema_id", "");
      if (schema_id.empty()) {
        callback->Failure(400, "workspace.listViews: missing schema_id");
        return true;
      }
      auto future = worker->Post([schema_id](aw::store::StoreApi& api) {
        std::vector<aw::store::ViewRow> rows;
        std::string err;
        if (!api.ListViews(schema_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListViews failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(ViewRowToJson(row));
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.getView") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto view_id = params.value("view_id", "");
      if (view_id.empty()) {
        callback->Failure(400, "workspace.getView: missing view_id");
        return true;
      }
      auto future = worker->Post([view_id](aw::store::StoreApi& api) {
        std::string err;
        const auto row = api.GetView(view_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "view not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["view"] = ViewRowToJson(*row);
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.queryView") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto view_id = params.value("view_id", "");
      if (view_id.empty()) {
        callback->Failure(400, "workspace.queryView: missing view_id");
        return true;
      }
      aw::store::ViewQueryParams query;
      int limit = params.value("limit", 0);
      if (limit < 0) limit = 0;
      if (limit > 200) limit = 200;
      query.limit = limit;
      if (params.contains("cursor") && !params.at("cursor").is_null()) {
        std::string cursor_err;
        const auto cursor = ParseViewCursor(params.at("cursor"), &cursor_err);
        if (!cursor) {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
        query.cursor = *cursor;
      }

      auto future = worker->Post([view_id, query](aw::store::StoreApi& api) {
        aw::store::ViewQueryResult result;
        std::string err;
        if (!api.QueryView(view_id, query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryView failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["schema_id"] = result.schema_id;
        resp["columns"] = result.columns;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : result.rows) {
          nlohmann::json values = nlohmann::json::object();
          for (size_t i = 0; i < result.columns.size(); ++i) {
            const auto& key = result.columns[i];
            if (i >= row.values_json.size() || !row.values_json[i]) {
              values[key] = nullptr;
              continue;
            }
            try {
              values[key] = aw::util::ParseJsonStrict(*row.values_json[i]);
            } catch (...) {
              values[key] = nullptr;
            }
          }
          nlohmann::json row_json;
          row_json["block_id"] = row.block_id;
          row_json["updated_at"] = row.updated_at_ms;
          row_json["values"] = std::move(values);
          resp["rows"].push_back(std::move(row_json));
        }
        if (result.next_cursor) {
          resp["next_cursor"] = ViewCursorToJson(*result.next_cursor);
        } else {
          resp["next_cursor"] = nullptr;
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.listChildren") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_id = params.value("parent_id", "");
      if (parent_id.empty()) {
        callback->Failure(400, "workspace.listChildren: missing parent_id");
        return true;
      }
      auto future = worker->Post([parent_id](aw::store::StoreApi& api) {
        std::vector<aw::store::BlockWithProperties> rows;
        std::string err;
        if (!api.ListChildrenOrdered(parent_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListChildrenOrdered failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(BlockWithPropertiesToJson(row));
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.getBlock") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto block_id = params.value("block_id", "");
      if (block_id.empty()) {
        callback->Failure(400, "workspace.getBlock: missing block_id");
        return true;
      }
      auto future = worker->Post([block_id](aw::store::StoreApi& api) {
        std::string err;
        const auto row = api.GetBlock(block_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "block not found");
          }
          return ErrorResponse(500, err);
        }
        const auto row_json = BlockWithPropertiesToJson(*row);
        nlohmann::json resp;
        resp["ok"] = true;
        resp["block"] = row_json["block"];
        resp["properties"] = row_json["properties"];
        resp["updated_at"] = row->block.updated_at_ms;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.createChildBlock") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_id = params.value("parent_id", "");
      const auto type = params.value("type", "");
      if (parent_id.empty() || type.empty()) {
        callback->Failure(400, "workspace.createChildBlock: missing parent_id or type");
        return true;
      }
      aw::store::PropertyMap props;
      if (params.contains("props") && !params.at("props").is_null()) {
        std::string parse_err;
        if (!ParsePropertyMap(params.at("props"), &props, &parse_err)) {
          callback->Failure(400, parse_err.c_str());
          return true;
        }
      }
      int insert_index = params.value("insert_index", -1);
      auto future = worker->Post([parent_id, type, props, insert_index](
                                     aw::store::StoreApi& api) {
        std::string err;
        std::string block_id;
        if (!api.CreateChildBlock(parent_id, type, props, insert_index, &block_id, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateChildBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["block_id"] = block_id;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.moveChildBlock") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto parent_id = params.value("parent_id", "");
      const auto block_id = params.value("block_id", "");
      if (parent_id.empty() || block_id.empty()) {
        callback->Failure(400, "workspace.moveChildBlock: missing parent_id or block_id");
        return true;
      }
      const int new_index = params.value("new_index", -1);
      auto future = worker->Post([parent_id, block_id, new_index](
                                     aw::store::StoreApi& api) {
        std::string err;
        if (!api.MoveChildBlock(parent_id, block_id, new_index, &err)) {
          return ErrorResponse(500, err.empty() ? "MoveChildBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.updateBlock") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto block_id = params.value("block_id", "");
      if (block_id.empty()) {
        callback->Failure(400, "workspace.updateBlock: missing block_id");
        return true;
      }
      aw::store::PropertyMap props;
      if (params.contains("patch") && !params.at("patch").is_null()) {
        std::string parse_err;
        if (!ParsePropertyMap(params.at("patch"), &props, &parse_err)) {
          callback->Failure(400, parse_err.c_str());
          return true;
        }
      }
      auto future = worker->Post([block_id, props](aw::store::StoreApi& api) {
        std::string err;
        if (!api.UpdateBlockProps(block_id, props, &err)) {
          return ErrorResponse(500, err.empty() ? "UpdateBlockProps failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.deleteBlock") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto block_id = params.value("block_id", "");
      if (block_id.empty()) {
        callback->Failure(400, "workspace.deleteBlock: missing block_id");
        return true;
      }
      const bool cascade = params.value("cascade", true);
      auto future = worker->Post([block_id, cascade](aw::store::StoreApi& api) {
        std::string err;
        if (!api.DeleteBlock(block_id, cascade, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.reindex") {
      const bool from_beginning = params.value("from_beginning", false);
      main_window_->RequestLogReindex(from_beginning);
      nlohmann::json resp;
      resp["ok"] = true;
      resp["requested"] = true;
      resp["from_beginning"] = from_beginning;
      callback->Success(aw::util::DumpCanonical(resp));
      return true;
    }

    if (method == "workspace.getIndexerStatus") {
      aw::integrations::LogIndexerStatus status;
      if (!main_window_->GetLogIndexerStatus(&status)) {
        callback->Failure(409, "log indexer not ready");
        return true;
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["state"] = status.state;
      resp["last_index_time"] = status.last_index_time_ms;
      resp["last_offset"] = status.last_offset;
      resp["last_error"] = status.last_error;
      callback->Success(aw::util::DumpCanonical(resp));
      return true;
    }

    if (method == "workspace.queryRuns") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      aw::store::RunQueryParams query;
      const auto status = params.value("status", "");
      if (!status.empty()) {
        query.status = status;
      }
      const auto origin = params.value("origin", "");
      if (!origin.empty()) {
        query.origin = origin;
      }
      int limit = params.value("limit", 50);
      if (limit <= 0) limit = 50;
      if (limit > 200) limit = 200;
      query.limit = limit;
      if (params.contains("cursor") && !params.at("cursor").is_null()) {
        std::string cursor_err;
        const auto cursor = ParseRunCursor(params.at("cursor"), &cursor_err);
        if (!cursor) {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
        query.cursor = *cursor;
      }

      auto future = worker->Post([query](aw::store::StoreApi& api) {
        aw::store::RunQueryResult result;
        std::string err;
        if (!api.QueryRuns(query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryRuns failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : result.rows) {
          resp["rows"].push_back(RunSummaryToJson(row));
        }
        if (result.next_cursor) {
          resp["next_cursor"] = RunCursorToJson(*result.next_cursor);
        } else {
          resp["next_cursor"] = nullptr;
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.getRunDetail") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto run_id = params.value("run_id", "");
      if (run_id.empty()) {
        callback->Failure(400, "workspace.getRunDetail: missing run_id");
        return true;
      }
      int limit = params.value("events_limit", 100);
      if (limit <= 0) limit = 100;
      if (limit > 500) limit = 500;
      std::optional<aw::store::LogEventQueryCursor> cursor;
      if (params.contains("events_cursor") && !params.at("events_cursor").is_null()) {
        std::string cursor_err;
        cursor = ParseEventCursor(params.at("events_cursor"), &cursor_err);
        if (!cursor) {
          callback->Failure(400, cursor_err.c_str());
          return true;
        }
      }

      auto future = worker->Post([run_id, limit, cursor](aw::store::StoreApi& api) {
        std::string err;
        const auto run = api.GetBlock(run_id, &err);
        if (!run) {
          if (err.empty()) {
            return ErrorResponse(404, "run not found");
          }
          return ErrorResponse(500, err);
        }

        std::vector<aw::store::RelationRow> rels;
        if (!api.ListRelationsFrom(run_id, "run_rebuild", &rels, &err)) {
          return ErrorResponse(500, err.empty() ? "ListRelationsFrom failed" : err);
        }

        std::vector<aw::store::BlockWithProperties> rebuilds;
        rebuilds.reserve(rels.size());
        for (const auto& rel : rels) {
          const auto rebuild = api.GetBlock(rel.to_id, &err);
          if (!rebuild) {
            if (!err.empty()) {
              return ErrorResponse(500, err);
            }
            continue;
          }
          rebuilds.push_back(*rebuild);
        }
        std::sort(rebuilds.begin(), rebuilds.end(),
                  [](const aw::store::BlockWithProperties& a,
                     const aw::store::BlockWithProperties& b) {
                    if (a.block.updated_at_ms != b.block.updated_at_ms) {
                      return a.block.updated_at_ms > b.block.updated_at_ms;
                    }
                    return a.block.id > b.block.id;
                  });

        aw::store::LogEventQueryParams events_params;
        events_params.run_id = run_id;
        events_params.limit = limit;
        events_params.cursor = cursor;
        aw::store::LogEventQueryResult events;
        if (!api.QueryLogEventsByRun(events_params, &events, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryLogEventsByRun failed" : err);
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["run"] = BlockWithPropertiesToJson(*run);
        resp["rebuilds"] = nlohmann::json::array();
        for (const auto& rebuild : rebuilds) {
          resp["rebuilds"].push_back(BlockWithPropertiesToJson(rebuild));
        }
        resp["events"] = nlohmann::json::array();
        for (const auto& event_row : events.rows) {
          resp["events"].push_back(LogEventRowToJson(event_row));
        }
        if (events.next_cursor) {
          resp["events_next_cursor"] = EventCursorToJson(*events.next_cursor);
        } else {
          resp["events_next_cursor"] = nullptr;
        }
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "workspace.getLogEventPayload") {
      auto worker = main_window_->store_worker();
      if (!worker) {
        callback->Failure(409, "store worker not ready");
        return true;
      }
      const auto event_id = params.value("event_id", "");
      if (event_id.empty()) {
        callback->Failure(400, "workspace.getLogEventPayload: missing event_id");
        return true;
      }

      auto future = worker->Post([event_id](aw::store::StoreApi& api) {
        std::string err;
        const auto payload = aw::integrations::FetchLogEventPayload(api, event_id, &err);
        if (!payload) {
          if (err.empty()) {
            return ErrorResponse(404, "event not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["meta"] = LogEventRowToJson(payload->meta);
        resp["payload"] = payload->payload;
        return OkResponse(resp);
      });
      StartAsyncResponse(callback, std::move(future));
      return true;
    }

    if (method == "runAdapter") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const auto adapter_id = params.value("adapter_id", "demo-site");
      const auto start_url =
          params.value("start_url", web->GetMainFrame()->GetURL().ToString());

      auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");
      auto runtime = std::make_shared<adapters::AdapterRuntime>(
          store, web, devtools, &main_window_->risk_policy());

      runtime->Run(adapter_id, start_url,
                   [callback, store, runtime](const adapters::RunResult& r) {
                     nlohmann::json resp;
                     resp["ok"] = r.ok;
                     resp["error"] = r.error;
                     resp["payload"] = r.payload.is_null() ? nlohmann::json::object() : r.payload;
                     callback->Success(resp.dump());
                   });
      return true;
    }

    if (method == "rebuildAdapter") {
      const auto web = main_window_->web_browser();
      const auto devtools = main_window_->web_devtools();
      if (!web || !devtools) {
        callback->Failure(409, "web browser not ready");
        return true;
      }

      const auto adapter_id = params.value("adapter_id", "");
      const auto element_name = params.value("element_name", "");
      const auto chosen_role = params.value("role", "");
      const auto chosen_name = params.value("name", "");
      const auto start_url =
          params.value("start_url", web->GetMainFrame()->GetURL().ToString());

      if (adapter_id.empty() || element_name.empty() || chosen_role.empty() ||
          chosen_name.empty()) {
        callback->Failure(400, "rebuildAdapter: missing adapter_id/element_name/role/name");
        return true;
      }

      auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");

      const std::string current_url = web->GetMainFrame()->GetURL().ToString();
      const std::string title = main_window_->web_title();

      devtools->Execute(
          "Accessibility.getFullAXTree", nlohmann::json::object(),
          [callback, store, web, devtools, current_url, title, adapter_id, element_name,
           chosen_role, chosen_name, start_url, this](bool ok, const nlohmann::json& payload,
                                                     const std::string& error) {
            if (!ok) {
              callback->Failure(500, error.c_str());
              return;
            }

            const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);

            std::string load_err;
            auto spec_opt = store->Load(adapter_id, &load_err);
            if (!spec_opt) {
              callback->Failure(404, ("adapter not found: " + load_err).c_str());
              return;
            }

            auto spec = std::move(*spec_opt);
            spec.match.origin = snapshot.origin;
            spec.fingerprint.method = "ax_tree_hash";
            spec.fingerprint.hash = snapshot.ax_tree_hash;
            spec.fingerprint.parts = adapters::ComputeFingerprintParts(snapshot);

            bool updated = false;
            for (auto& st : spec.states) {
              for (auto& el : st.elements) {
                if (el.name != element_name) continue;
                adapters::Locator ax;
                ax.type = "ax";
                ax.ax = adapters::LocatorAx{.role = chosen_role, .name = chosen_name};
                adapters::Locator text;
                text.type = "text";
                text.text = adapters::LocatorText{.contains = chosen_name};
                el.locators.insert(el.locators.begin(), std::move(text));
                el.locators.insert(el.locators.begin(), std::move(ax));
                updated = true;
              }
            }

            if (!updated) {
              callback->Failure(404, "element not found in adapter");
              return;
            }

            std::string save_err;
            if (!store->Save(spec, &save_err)) {
              callback->Failure(500, ("failed to save adapter: " + save_err).c_str());
              return;
            }

            audit::GlobalActionLog().Append(nlohmann::json{
                {"ts", NowIsoUtc()},
                {"level", "audit"},
                {"kind", "rebuild_apply"},
                {"run_id", "ui"},
                {"origin", snapshot.origin},
                {"url", snapshot.url},
                {"adapter_id", adapter_id},
                {"state_id", ""},
                {"payload",
                 {{"element_name", element_name},
                  {"role", chosen_role},
                  {"name", chosen_name},
                  {"new_fingerprint", snapshot.ax_tree_hash}}}});

            auto runtime = std::make_shared<adapters::AdapterRuntime>(
                store, web, devtools, &main_window_->risk_policy());
            runtime->Run(adapter_id, start_url,
                         [callback, runtime, store](const adapters::RunResult& r) {
                           nlohmann::json resp;
                           resp["ok"] = r.ok;
                           resp["error"] = r.error;
                           resp["payload"] =
                               r.payload.is_null() ? nlohmann::json::object() : r.payload;
                           callback->Success(resp.dump());
                         });
          });
      return true;
    }

    callback->Failure(404, ("unknown method: " + method).c_str());
    return true;
  } catch (const std::exception& e) {
    spdlog::warn("IPC parse/dispatch failed: {}", e.what());
    callback->Failure(400, e.what());
    return true;
  }
}

void IpcRouter::OnQueryCanceled(CefRefPtr<CefBrowser> /*browser*/,
                                CefRefPtr<CefFrame> /*frame*/,
                                int64_t /*query_id*/) {}

}  // namespace aw
