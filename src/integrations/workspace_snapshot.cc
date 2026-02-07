#include "integrations/workspace_snapshot.h"

#include <algorithm>
#include <filesystem>

#include "store/store_api.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw::integrations {
namespace {

store::PropertyValue TextProp(const std::string& value) {
  return store::PropertyValue{"text", util::DumpCanonical(nlohmann::json(value))};
}

store::PropertyValue BoolProp(bool value) {
  return store::PropertyValue{"bool", util::DumpCanonical(nlohmann::json(value))};
}

store::PropertyValue TimestampProp(int64_t value) {
  return store::PropertyValue{"timestamp", util::DumpCanonical(nlohmann::json(value))};
}

store::PropertyValue NumberProp(int64_t value) {
  return store::PropertyValue{"number", util::DumpCanonical(nlohmann::json(value))};
}

std::optional<std::string> ReadPropText(const store::PropertyMap& props,
                                        const std::string& key) {
  const auto it = props.find(key);
  if (it == props.end()) {
    return std::nullopt;
  }
  try {
    const auto parsed = util::ParseJsonStrict(it->second.value_json);
    if (parsed.is_string()) {
      return parsed.get<std::string>();
    }
  } catch (...) {
  }
  return std::nullopt;
}

std::optional<bool> ReadPropBool(const store::PropertyMap& props, const std::string& key) {
  const auto it = props.find(key);
  if (it == props.end()) {
    return std::nullopt;
  }
  try {
    const auto parsed = util::ParseJsonStrict(it->second.value_json);
    if (parsed.is_boolean()) {
      return parsed.get<bool>();
    }
  } catch (...) {
  }
  return std::nullopt;
}

std::filesystem::path SnapshotPayloadPath(const std::string& snapshot_id) {
  return util::GetAppDataDir() / "workspace" / "snapshots" /
         (snapshot_id + ".json");
}

std::optional<std::filesystem::path> ResolvePayloadRef(const std::string& payload_ref) {
  const auto root = util::GetAppDataDir() / "workspace";
  const auto candidate = root / util::Utf8ToPath(payload_ref);
  const auto canonical = util::TryCanonicalize(candidate);
  if (!canonical) {
    return std::nullopt;
  }
  if (!util::IsPathWithinRoot(*canonical, root)) {
    return std::nullopt;
  }
  return canonical;
}

void RemovePayloadFile(const std::string& snapshot_id) {
  std::error_code ec;
  std::filesystem::remove(SnapshotPayloadPath(snapshot_id), ec);
}

}  // namespace

bool CreateSnapshotBlock(store::StoreApi& api,
                         const SnapshotCreateParams& params,
                         SnapshotRecord* out,
                         std::string* error) {
  if (!out) {
    if (error) *error = "snapshot output is null";
    return false;
  }
  if (params.kind.empty() || params.reason.empty()) {
    if (error) *error = "snapshot kind/reason is required";
    return false;
  }

  std::string relation_from_id = kWorkspaceRootBlockId;
  std::string relation_type = kWorkspaceSnapshotRelation;
  std::string scope = params.scope.empty() ? "workspace" : params.scope;
  if (scope == "pane") {
    if (!params.scope_id || params.scope_id->empty()) {
      if (error) *error = "pane scope requires scope_id";
      return false;
    }
    relation_from_id = *params.scope_id;
    relation_type = kPaneSnapshotRelation;
  } else {
    scope = "workspace";
    if (params.scope_id && !params.scope_id->empty()) {
      relation_from_id = *params.scope_id;
    }
  }

  store::PropertyMap props;
  if (!params.title.empty()) {
    props["_title"] = TextProp(params.title);
  }
  props["_kind"] = TextProp(params.kind);
  props["_reason"] = TextProp(params.reason);
  props["_scope"] = TextProp(scope);
  props["_scope_id"] = TextProp(relation_from_id);
  props["_pinned"] = BoolProp(params.pinned);
  if (params.note && !params.note->empty()) {
    props["_note"] = TextProp(*params.note);
  }
  if (params.idem && !params.idem->empty()) {
    props["_idem"] = TextProp(*params.idem);
  }

  std::string snapshot_id;
  if (!api.CreateBlock("snapshot", kWorkspaceRootBlockId, props, &snapshot_id,
                       error)) {
    return false;
  }

  SnapshotPayloadInfo payload_info;
  if (!WriteSnapshotPayloadFile(snapshot_id, params.payload, &payload_info, error)) {
    api.DeleteBlock(snapshot_id, false, nullptr);
    return false;
  }

  if (!api.AddRelation(relation_from_id, snapshot_id, relation_type,
                       error)) {
    api.DeleteBlock(snapshot_id, false, nullptr);
    RemovePayloadFile(snapshot_id);
    return false;
  }

  std::string get_err;
  const auto block = api.GetBlock(snapshot_id, &get_err);
  if (!block) {
    if (error) *error = get_err.empty() ? "snapshot block missing" : get_err;
    api.DeleteBlock(snapshot_id, false, nullptr);
    RemovePayloadFile(snapshot_id);
    return false;
  }

  store::PropertyMap patch;
  patch["_payload_ref"] = TextProp(payload_info.payload_ref);
  patch["_payload_digest"] = TextProp(payload_info.payload_digest);
  patch["_payload_size"] = NumberProp(payload_info.payload_size);
  patch["_created_at"] = TimestampProp(block->block.created_at_ms);

  if (!api.UpdateBlock(snapshot_id, patch, block->block.updated_at_ms, error)) {
    api.DeleteBlock(snapshot_id, false, nullptr);
    RemovePayloadFile(snapshot_id);
    return false;
  }

  out->snapshot_id = snapshot_id;
  out->created_at_ms = block->block.created_at_ms;
  out->payload_info = std::move(payload_info);
  return true;
}

bool SetSnapshotPinned(store::StoreApi& api,
                       const std::string& snapshot_id,
                       bool pinned,
                       std::string* error) {
  if (snapshot_id.empty()) {
    if (error) *error = "snapshot_id is required";
    return false;
  }
  store::PropertyMap patch;
  patch["_pinned"] = BoolProp(pinned);
  return api.UpdateBlock(snapshot_id, patch, 0, error);
}

bool DeleteSnapshot(store::StoreApi& api,
                    const std::string& snapshot_id,
                    std::string* error) {
  if (snapshot_id.empty()) {
    if (error) *error = "snapshot_id is required";
    return false;
  }
  std::string err;
  auto block = api.GetBlock(snapshot_id, &err);
  if (!block) {
    if (error) *error = err.empty() ? "snapshot not found" : err;
    return false;
  }
  const auto payload_ref = ReadPropText(block->properties, "_payload_ref");

  if (!api.DeleteBlock(snapshot_id, false, &err)) {
    if (error) *error = err.empty() ? "DeleteBlock failed" : err;
    return false;
  }

  if (payload_ref && !payload_ref->empty()) {
    if (const auto path = ResolvePayloadRef(*payload_ref)) {
      std::error_code ec;
      std::filesystem::remove(*path, ec);
    }
  }
  return true;
}

bool EnforceAutoSnapshotRetention(store::StoreApi& api,
                                  const std::string& workspace_id,
                                  int max_keep,
                                  int* out_deleted,
                                  std::string* error) {
  if (out_deleted) {
    *out_deleted = 0;
  }
  if (workspace_id.empty()) {
    if (error) *error = "workspace_id is required";
    return false;
  }
  if (max_keep <= 0) {
    max_keep = kAutoSnapshotRetentionMax;
  }

  std::vector<store::RelationRow> rels;
  std::string err;
  if (!api.ListRelationsFrom(workspace_id, kWorkspaceSnapshotRelation, &rels, &err)) {
    if (error) *error = err.empty() ? "ListRelationsFrom failed" : err;
    return false;
  }

  struct AutoSnapshot {
    std::string id;
    int64_t created_at_ms = 0;
  };
  std::vector<AutoSnapshot> autos;
  for (const auto& rel : rels) {
    auto block = api.GetBlock(rel.to_id, &err);
    if (!block) {
      continue;
    }
    if (block->block.type != "snapshot") {
      continue;
    }
    const auto kind = ReadPropText(block->properties, "_kind").value_or("");
    if (kind != "auto") {
      continue;
    }
    const bool pinned = ReadPropBool(block->properties, "_pinned").value_or(false);
    if (pinned) {
      continue;
    }
    autos.push_back({block->block.id, block->block.created_at_ms});
  }

  std::sort(autos.begin(), autos.end(),
            [](const AutoSnapshot& a, const AutoSnapshot& b) {
              if (a.created_at_ms != b.created_at_ms) {
                return a.created_at_ms > b.created_at_ms;
              }
              return a.id > b.id;
            });

  if (static_cast<int>(autos.size()) <= max_keep) {
    return true;
  }

  for (size_t i = static_cast<size_t>(max_keep); i < autos.size(); ++i) {
    if (!DeleteSnapshot(api, autos[i].id, &err)) {
      if (error) *error = err.empty() ? "DeleteSnapshot failed" : err;
      return false;
    }
    if (out_deleted) {
      (*out_deleted)++;
    }
  }
  return true;
}

bool SnapshotIdemExists(store::StoreApi& api,
                        const std::string& workspace_id,
                        const std::string& idem,
                        bool* out_exists,
                        std::string* error) {
  if (!out_exists) {
    if (error) *error = "out_exists is null";
    return false;
  }
  *out_exists = false;
  if (workspace_id.empty() || idem.empty()) {
    return true;
  }
  std::vector<store::RelationRow> rels;
  std::string err;
  if (!api.ListRelationsFrom(workspace_id, kWorkspaceSnapshotRelation, &rels, &err)) {
    if (error) *error = err.empty() ? "ListRelationsFrom failed" : err;
    return false;
  }
  for (const auto& rel : rels) {
    auto block = api.GetBlock(rel.to_id, &err);
    if (!block) {
      continue;
    }
    const auto stored = ReadPropText(block->properties, "_idem").value_or("");
    if (!stored.empty() && stored == idem) {
      *out_exists = true;
      return true;
    }
  }
  return true;
}

}  // namespace aw::integrations
