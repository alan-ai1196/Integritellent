#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "nlohmann/json.hpp"
#include "store/store_api.h"

namespace aw::runner::shared
{

nlohmann::json BuildSnapshotSelfcheckPayload(const std::string &kind,
                                             const std::string &reason);

std::optional<std::string> MapSnapshotEventTypeToReason(const std::string &event_type);

struct ParsedSnapshotLogEvent
{
  std::string event_id;
  std::string event_type;
};

bool ParseLogEventsForSnapshotSelfcheck(const std::filesystem::path &actions_path,
                                        std::vector<ParsedSnapshotLogEvent> *out,
                                        std::string *error);

struct AutoSnapshotCreateStats
{
  int created = 0;
  int skipped = 0;
};

AutoSnapshotCreateStats CreateAutoSnapshotsFromEvents(aw::store::StoreApi &api,
                                                      const std::vector<ParsedSnapshotLogEvent> &events,
                                                      std::string *error);

bool QuerySnapshotIdsFromView(aw::store::StoreApi &api,
                              std::vector<std::string> *out,
                              std::string *error);

struct SnapshotValidationResult
{
  int total = 0;
  int manual = 0;
  int auto_count = 0;
  int auto_unpinned = 0;
  bool has_auto_reason = false;
  std::unordered_set<std::string> auto_idems;
  std::string selfcheck_manual_id;
  std::string selfcheck_payload_ref;
};

bool ValidateSnapshots(aw::store::StoreApi &api,
                       const std::vector<std::string> &snapshot_ids,
                       const std::unordered_set<std::string> &relation_ids,
                       SnapshotValidationResult *out,
                       std::vector<std::string> *warnings,
                       std::string *error);

} // namespace aw::runner::shared
