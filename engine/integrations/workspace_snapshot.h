#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "integrations/snapshot_payload.h"
#include "nlohmann/json.hpp"

namespace aw {
namespace store {
class StoreApi;
}

namespace integrations {

constexpr const char kWorkspaceRootBlockId[] = "page_home";
constexpr const char kWorkspaceSnapshotRelation[] = "workspace->snapshot";
constexpr const char kPaneSnapshotRelation[] = "pane->snapshot";
constexpr int kAutoSnapshotRetentionMax = 100;

struct SnapshotCreateParams {
  std::string title;
  std::string kind;
  std::string reason;
  std::optional<std::string> note;
  bool pinned = false;
  std::optional<std::string> idem;
  std::string scope = "workspace";  // workspace | pane
  std::optional<std::string> scope_id;
  nlohmann::json payload;
};

struct SnapshotRecord {
  std::string snapshot_id;
  int64_t created_at_ms = 0;
  SnapshotPayloadInfo payload_info;
};

bool CreateSnapshotBlock(store::StoreApi& api,
                         const SnapshotCreateParams& params,
                         SnapshotRecord* out,
                         std::string* error);

bool SetSnapshotPinned(store::StoreApi& api,
                       const std::string& snapshot_id,
                       bool pinned,
                       std::string* error);

bool DeleteSnapshot(store::StoreApi& api,
                    const std::string& snapshot_id,
                    std::string* error);

bool EnforceAutoSnapshotRetention(store::StoreApi& api,
                                  const std::string& workspace_id,
                                  int max_keep,
                                  int* out_deleted,
                                  std::string* error);

bool SnapshotIdemExists(store::StoreApi& api,
                        const std::string& workspace_id,
                        const std::string& idem,
                        bool* out_exists,
                        std::string* error);

}  // namespace integrations
}  // namespace aw
