#include "store/store_seed.h"

#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "store/store_api.h"
#include "util/json_canon.h"

namespace aw::store {
namespace {

int64_t NowUnixMs() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

struct SchemaSeed {
  std::string schema_id;
  std::string name;
  std::string schema_json;
};

struct ViewSeed {
  std::string view_id;
  std::string schema_id;
  std::string name;
  std::string view_type;
  std::string view_json;
};

std::string BuildSchemaJson(const std::string& schema_id, const std::string& name,
                            const std::string& block_type, const std::string& title_key,
                            const nlohmann::json& properties) {
  nlohmann::json schema;
  schema["schema_version"] = "0.1";
  schema["schema_id"] = schema_id;
  schema["name"] = name;
  schema["block_type"] = block_type;
  schema["title_key"] = title_key;
  schema["properties"] = properties;
  return aw::util::DumpCanonical(schema);
}

std::string BuildViewJson(const std::string& view_id, const std::string& schema_id,
                          const std::string& name, const std::string& type,
                          const nlohmann::json& columns, const nlohmann::json& filters,
                          const nlohmann::json& sort, int page_size) {
  nlohmann::json view;
  view["view_version"] = "0.1";
  view["view_id"] = view_id;
  view["schema_id"] = schema_id;
  view["name"] = name;
  view["type"] = type;
  view["columns"] = columns;
  view["filters"] = filters;
  view["sort"] = sort;
  view["page_size"] = page_size;
  return aw::util::DumpCanonical(view);
}

bool EnsureSchema(StoreApi& api, const SchemaSeed& seed, std::string* error) {
  std::string err;
  const auto existing = api.GetSchema(seed.schema_id, &err);
  if (!err.empty()) {
    if (error) *error = err;
    return false;
  }
  if (existing) {
    return true;
  }
  if (!api.UpsertSchema(seed.schema_id, seed.name, seed.schema_json, &err)) {
    if (error) *error = err.empty() ? "UpsertSchema failed" : err;
    return false;
  }
  return true;
}

bool EnsureView(StoreApi& api, const ViewSeed& seed, std::string* error) {
  std::string err;
  const auto existing = api.GetView(seed.view_id, &err);
  if (!err.empty()) {
    if (error) *error = err;
    return false;
  }
  if (existing) {
    return true;
  }
  if (!api.UpsertView(seed.view_id, seed.schema_id, seed.name, seed.view_type,
                      seed.view_json, &err)) {
    if (error) *error = err.empty() ? "UpsertView failed" : err;
    return false;
  }
  return true;
}

bool EnsureHomePage(StoreApi& api, std::string* error) {
  const std::string home_id = "page_home";
  std::string err;
  const auto existing = api.GetBlock(home_id, &err);
  if (!err.empty()) {
    if (error) *error = err;
    return false;
  }
  if (existing) {
    return true;
  }

  const int64_t now_ms = NowUnixMs();
  BlockRow home;
  home.id = home_id;
  home.type = "page";
  home.created_at_ms = now_ms;
  home.updated_at_ms = now_ms;
  if (!api.UpsertBlockRow(home, &err)) {
    if (error) *error = err.empty() ? "UpsertBlockRow failed" : err;
    return false;
  }
  const std::string home_title = aw::util::DumpCanonical(nlohmann::json("Home"));
  if (!api.UpsertProperty(home_id, "_title", "text", home_title, &err)) {
    if (error) *error = err.empty() ? "UpsertProperty failed" : err;
    return false;
  }

  const std::vector<std::pair<std::string, std::string>> paragraphs = {
      {"page_home_p1", "Welcome to Integritellent."},
      {"page_home_p2", "Use Pages to keep notes and code snippets with your runs."},
  };
  for (const auto& [block_id, text] : paragraphs) {
    const auto exists = api.GetBlock(block_id, &err);
    if (!err.empty()) {
      if (error) *error = err;
      return false;
    }
    if (exists) {
      continue;
    }
    BlockRow child;
    child.id = block_id;
    child.type = "paragraph";
    child.parent_id = home_id;
    child.created_at_ms = now_ms;
    child.updated_at_ms = now_ms;
    if (!api.UpsertBlockRow(child, &err)) {
      if (error) *error = err.empty() ? "UpsertBlockRow failed" : err;
      return false;
    }
    const std::string text_json = aw::util::DumpCanonical(nlohmann::json(text));
    if (!api.UpsertProperty(block_id, "text", "text", text_json, &err)) {
      if (error) *error = err.empty() ? "UpsertProperty failed" : err;
      return false;
    }
  }
  return true;
}

}  // namespace

bool SeedWorkspace(StoreApi& api, std::string* error) {
  const nlohmann::json runs_props = {
      {"_title", {{"type", "text"}}},
      {"_status", {{"type", "select"}, {"options", {"SUCCESS", "FAILED", "REBUILD"}}}},
      {"_origin", {{"type", "text"}}},
      {"_url", {{"type", "text"}}},
      {"_started_at", {{"type", "timestamp"}}},
      {"_ended_at", {{"type", "timestamp"}}},
      {"_error", {{"type", "text"}}},
  };
  const nlohmann::json rebuild_props = {
      {"_title", {{"type", "text"}}},
      {"_status", {{"type", "select"}, {"options", {"REBUILD", "APPLIED", "FAILED"}}}},
      {"_reason", {{"type", "text"}}},
      {"_patch_summary", {{"type", "text"}}},
      {"_started_at", {{"type", "timestamp"}}},
      {"_ended_at", {{"type", "timestamp"}}},
  };
  const nlohmann::json adapter_props = {
      {"_title", {{"type", "text"}}},
      {"_status", {{"type", "text"}}},
      {"_origin", {{"type", "text"}}},
  };
  const nlohmann::json page_props = {
      {"_title", {{"type", "text"}}},
  };
  const nlohmann::json snapshot_props = {
      {"_title", {{"type", "text"}}},
      {"_kind", {{"type", "select"}, {"options", {"manual", "auto"}}}},
      {"_reason",
       {{"type", "select"},
        {"options",
         {"manual_freeze", "run_start", "run_success", "run_fail", "rebuild_enter",
          "rebuild_apply"}}}},
      {"_created_at", {{"type", "timestamp"}}},
      {"_pinned", {{"type", "bool"}}},
      {"_note", {{"type", "text"}}},
      {"_payload_ref", {{"type", "text"}}},
      {"_payload_digest", {{"type", "text"}}},
      {"_payload_size", {{"type", "number"}}},
      {"_idem", {{"type", "text"}}},
  };

  const std::vector<SchemaSeed> schema_seeds = {
      {"runs", "Runs",
       BuildSchemaJson("runs", "Runs", "run", "_title", runs_props)},
      {"rebuilds", "Rebuilds",
       BuildSchemaJson("rebuilds", "Rebuilds", "rebuild", "_title", rebuild_props)},
      {"adapters", "Adapters",
       BuildSchemaJson("adapters", "Adapters", "adapter", "_title", adapter_props)},
      {"pages", "Pages", BuildSchemaJson("pages", "Pages", "page", "_title", page_props)},
      {"snapshots", "Snapshots",
       BuildSchemaJson("snapshots", "Snapshots", "snapshot", "_title",
                       snapshot_props)},
  };

  for (const auto& seed : schema_seeds) {
    if (!EnsureSchema(api, seed, error)) {
      return false;
    }
  }

  const nlohmann::json runs_columns = {
      "_title", "_status", "_origin", "_url", "_started_at", "_ended_at"};
  const nlohmann::json rebuild_columns = {
      "_title", "_status", "_reason", "_patch_summary", "_started_at", "_ended_at"};
  const nlohmann::json adapter_columns = {"_title", "_status", "_origin"};
  const nlohmann::json page_columns = {"_title"};
  const nlohmann::json snapshot_columns = {"_kind", "_reason", "_pinned", "_note"};
  const nlohmann::json empty_filters = nlohmann::json::array();
  const nlohmann::json failed_filters =
      nlohmann::json::array({{{"op", "eq"}, {"key", "_status"}, {"value", "FAILED"}}});
  const nlohmann::json sort_started_desc = {{"key", "_started_at"}, {"dir", "desc"}};
  const nlohmann::json sort_title_asc = {{"key", "_title"}, {"dir", "asc"}};
  const nlohmann::json sort_created_desc = {{"key", "created_at"}, {"dir", "desc"}};
  const nlohmann::json snapshot_auto_filters =
      nlohmann::json::array({{{"op", "eq"}, {"key", "_kind"}, {"value", "auto"}}});
  const nlohmann::json snapshot_manual_filters =
      nlohmann::json::array({{{"op", "eq"}, {"key", "_kind"}, {"value", "manual"}}});

  const std::vector<ViewSeed> view_seeds = {
      {"runs_all",
       "runs",
       "All Runs",
       "table",
       BuildViewJson("runs_all", "runs", "All Runs", "table", runs_columns, empty_filters,
                     sort_started_desc, 50)},
      {"runs_failed",
       "runs",
       "Failed Runs",
       "table",
       BuildViewJson("runs_failed", "runs", "Failed Runs", "table", runs_columns,
                     failed_filters, sort_started_desc, 50)},
      {"rebuilds_all",
       "rebuilds",
       "All Rebuilds",
       "table",
       BuildViewJson("rebuilds_all", "rebuilds", "All Rebuilds", "table",
                     rebuild_columns, empty_filters, sort_started_desc, 50)},
      {"adapters_all",
       "adapters",
       "All Adapters",
       "table",
       BuildViewJson("adapters_all", "adapters", "All Adapters", "table",
                     adapter_columns, empty_filters, sort_title_asc, 50)},
      {"pages_all",
       "pages",
       "All Pages",
       "table",
       BuildViewJson("pages_all", "pages", "All Pages", "table", page_columns,
                     empty_filters, sort_title_asc, 50)},
      {"snapshots_all",
       "snapshots",
       "All Snapshots",
       "table",
       BuildViewJson("snapshots_all", "snapshots", "All Snapshots", "table",
                     snapshot_columns, empty_filters, sort_created_desc, 100)},
      {"snapshots_auto",
       "snapshots",
       "Auto Snapshots",
       "table",
       BuildViewJson("snapshots_auto", "snapshots", "Auto Snapshots", "table",
                     snapshot_columns, snapshot_auto_filters, sort_created_desc, 100)},
      {"snapshots_manual",
       "snapshots",
       "Manual Snapshots",
       "table",
       BuildViewJson("snapshots_manual", "snapshots", "Manual Snapshots", "table",
                     snapshot_columns, snapshot_manual_filters, sort_created_desc,
                     100)},
  };

  for (const auto& seed : view_seeds) {
    if (!EnsureView(api, seed, error)) {
      return false;
    }
  }

  if (!EnsureHomePage(api, error)) {
    return false;
  }

  return true;
}

}  // namespace aw::store
